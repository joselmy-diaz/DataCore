/**
 * @file arena.c
 * @brief Arena, heaps y registro de tipos (plan 4.1, 4.3 y 5.2).
 */
#include "chaos.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arena.h"
#include "logging.h"

#define CACHE_REFILL   256u   // índices que toma un heap de la lista global
#define CACHE_HIGH     512u   // por encima de esto devuelve la mitad
#define DEFAULT_CHUNK_BYTES (1u << 18)   // ~256 KB de datos por chunk
#define MAX_CHUNK_SHIFT 12u              // como mucho 4096 slots por chunk
#define MIN_CHUNK_SHIFT 4u

_Atomic(Pool*) dc_pools[256];
_Thread_local KHeap* tls_heap = NULL;

static pthread_mutex_t g_registry_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_heap_ids_lock = PTHREAD_MUTEX_INITIALIZER;
static uint8_t  g_heap_ids[(DC_MAX_HEAPS + 1) / 8 + 1];
static _Atomic size_t g_shared_live = 0;
#ifdef NDEBUG
static _Atomic bool g_owner_checks = false;
#else
static _Atomic bool g_owner_checks = true;
#endif

// Heap propio de un hilo sin VM (se crea al primer uso y se destruye al salir)
static pthread_key_t  g_thread_heap_key;
static pthread_once_t g_key_once = PTHREAD_ONCE_INIT;
static _Thread_local KHeap* tls_thread_heap = NULL;

void dc_set_owner_checks(bool on) { atomic_store(&g_owner_checks, on); }
bool dc_owner_checks_enabled(void) { return atomic_load_explicit(&g_owner_checks, memory_order_relaxed); }

_Noreturn void dc__owner_violation(KValue v, uint16_t owner, uint16_t current) {
    LOG_ERROR("DataCore: acceso a un objeto local de otro heap: tipo %s (%u), índice %u, "
              "dueño %u, heap actual %u",
              dc_type_name(kv_handle_type(v)), kv_handle_type(v), kv_handle_index(v),
              owner, current);
    fflush(NULL);
    abort();
}

// ---------------------------------------------------------------------------
// Registro de tipos
// ---------------------------------------------------------------------------

static uint32_t pick_chunk_shift(uint32_t stride) {
    uint32_t shift = MAX_CHUNK_SHIFT;
    while (shift > MIN_CHUNK_SHIFT && ((size_t)stride << shift) > DEFAULT_CHUNK_BYTES) shift--;
    return shift;
}

static Pool* pool_new(uint8_t type, uint32_t size, DcDestroyFn destroy, DcShareFn share,
                      const char* name, uint32_t max_index) {
    Pool* p = calloc(1, sizeof(Pool));
    if (!p) return NULL;
    p->type = type;
    p->slot_size = size;
    p->stride = (uint32_t)((8u + size + 7u) & ~7u);
    p->chunk_shift = pick_chunk_shift(p->stride);
    uint64_t cap = (uint64_t)KV_MAX_INDEX;
    if (max_index && max_index < cap) cap = max_index;
    // límite de chunks: como mucho 65536 punteros por pool
    uint64_t chunks = (cap >> p->chunk_shift) + 1;
    if (chunks > 65536) {
        chunks = 65536;
        cap = (chunks << p->chunk_shift) - 1;
    }
    p->max_index = (uint32_t)cap;
    p->max_chunks = (uint32_t)chunks;
    p->destroy = destroy;
    p->share = share;
    p->name = name ? strdup(name) : NULL;
    p->data = calloc(p->max_chunks, sizeof(*p->data));
    p->meta = calloc(p->max_chunks, sizeof(*p->meta));
    if (!p->data || !p->meta) {
        free(p->data); free(p->meta); free((char*)p->name); free(p);
        return NULL;
    }
    pthread_mutex_init(&p->grow_lock, NULL);
    p->global_free = 0;
    atomic_init(&p->next_index, 1);   // el índice 0 está reservado
    return p;
}

static bool register_locked(uint8_t type, uint32_t size, DcDestroyFn destroy, DcShareFn share,
                            const char* name, uint32_t max_index) {
    if (atomic_load_explicit(&dc_pools[type], memory_order_relaxed)) return false;
    Pool* p = pool_new(type, size, destroy, share, name, max_index);
    if (!p) return false;
    atomic_store_explicit(&dc_pools[type], p, memory_order_release);
    return true;
}

bool dc_type_register_ex(uint8_t type, uint32_t size, DcDestroyFn destroy, DcShareFn share,
                         const char* name, uint32_t max_index) {
    pthread_mutex_lock(&g_registry_lock); DC_CHAOS_YIELD();
    bool ok = register_locked(type, size, destroy, share, name, max_index);
    pthread_mutex_unlock(&g_registry_lock);
    if (!ok) LOG_DEBUG("dc_type_register: el tipo %u ya existe o falta memoria", type);
    return ok;
}

bool dc_type_register(uint8_t type, uint32_t size, DcDestroyFn destroy, DcShareFn share,
                      const char* name) {
    return dc_type_register_ex(type, size, destroy, share, name, 0);
}

int dc_type_alloc(uint32_t size, DcDestroyFn destroy, DcShareFn share, const char* name) {
    pthread_mutex_lock(&g_registry_lock); DC_CHAOS_YIELD();
    int got = -1;
    for (int t = DC_TYPE_PLUGIN_FIRST; t <= DC_TYPE_PLUGIN_LAST; t++) {
        if (!atomic_load_explicit(&dc_pools[t], memory_order_relaxed)) {
            if (register_locked((uint8_t)t, size, destroy, share, name, 0)) got = t;
            break;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);
    if (got < 0) LOG_ERROR("dc_type_alloc: no quedan tipos libres para plugins (128–255)");
    return got;
}

bool dc_type_is_registered(uint8_t type) {
    return atomic_load_explicit(&dc_pools[type], memory_order_acquire) != NULL;
}

const char* dc_type_name(uint8_t type) {
    Pool* p = atomic_load_explicit(&dc_pools[type], memory_order_acquire);
    return (p && p->name) ? p->name : "?";
}

int dc_type_find(const char* name) {
    if (!name) return -1;
    for (int t = 0; t < 256; t++) {
        Pool* p = atomic_load_explicit(&dc_pools[t], memory_order_acquire);
        if (p && p->name && strcmp(p->name, name) == 0) return t;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Heaps
// ---------------------------------------------------------------------------

static void thread_heap_dtor(void* h) {
    if (h) dc_heap_destroy((KHeap*)h);
}

static void make_key(void) { pthread_key_create(&g_thread_heap_key, thread_heap_dtor); }

static int heap_id_take(void) {
    pthread_mutex_lock(&g_heap_ids_lock); DC_CHAOS_YIELD();
    int got = -1;
    for (int i = 1; i <= DC_MAX_HEAPS; i++) {
        if (!(g_heap_ids[i >> 3] & (1u << (i & 7)))) {
            g_heap_ids[i >> 3] |= (uint8_t)(1u << (i & 7));
            got = i;
            break;
        }
    }
    pthread_mutex_unlock(&g_heap_ids_lock);
    return got;
}

static void heap_id_put(int id) {
    pthread_mutex_lock(&g_heap_ids_lock); DC_CHAOS_YIELD();
    g_heap_ids[id >> 3] &= (uint8_t)~(1u << (id & 7));
    pthread_mutex_unlock(&g_heap_ids_lock);
}

KHeap* dc_heap_create(const char* name) {
    dc_init();
    int id = heap_id_take();
    if (id < 0) {
        LOG_ERROR("dc_heap_create: no quedan ids de heap");
        return NULL;
    }
    KHeap* h = calloc(1, sizeof(KHeap));
    if (!h) { heap_id_put(id); return NULL; }
    h->id = (uint16_t)id;
    h->name = name;
    return h;
}

static void cache_return_all(KHeap* h, uint8_t type) {
    IndexCache* c = &h->caches[type];
    if (!c->count) { free(c->idx); c->idx = NULL; c->cap = 0; return; }
    Pool* p = atomic_load_explicit(&dc_pools[type], memory_order_acquire);
    if (p) {
        pthread_mutex_lock(&p->grow_lock); DC_CHAOS_YIELD();
        for (uint32_t i = 0; i < c->count; i++) {
            SlotMeta* m = dc__meta(p, c->idx[i]);
            m->next_free = p->global_free;
            p->global_free = c->idx[i];
            p->global_free_count++;
        }
        pthread_mutex_unlock(&p->grow_lock);
    }
    free(c->idx);
    c->idx = NULL; c->count = c->cap = 0;
}

static size_t report_live(const KHeap* h) {
    size_t n = 0;
    for (int t = 0; t < 256; t++) {
        Pool* p = atomic_load_explicit(&dc_pools[t], memory_order_acquire);
        if (!p) continue;
        uint32_t next = atomic_load_explicit(&p->next_index, memory_order_acquire);
        for (uint32_t i = 1; i < next; i++) {
            SlotMeta* m = dc__meta(p, i);
            if (!m) continue;
            uint64_t st = atomic_load_explicit(&m->state, memory_order_acquire);
            if ((DC_ST_FLAGS(st) & SLOT_LIVE) && !(DC_ST_FLAGS(st) & (SLOT_SHARED | SLOT_IMMORTAL))
                && DC_ST_OWNER(st) == h->id) {
                if (n < 32)
                    LOG_WARN("  objeto vivo: %s índice %u (lrefs %u)", p->name ? p->name : "?", i, m->lrefs);
                n++;
            }
        }
    }
    return n;
}

size_t dc_heap_destroy(KHeap* h) {
    if (!h) return 0;
    size_t live = h->live;
#ifndef NDEBUG
    if (live) {
        LOG_WARN("dc_heap_destroy(%s): quedan %zu objetos vivos (fugas o ciclos)",
                 h->name ? h->name : "heap", live);
        report_live(h);
    }
#endif
    for (int t = 0; t < 256; t++) cache_return_all(h, (uint8_t)t);
    if (tls_heap == h) tls_heap = NULL;
    if (tls_thread_heap == h) {
        tls_thread_heap = NULL;
        pthread_setspecific(g_thread_heap_key, NULL);
    }
    heap_id_put(h->id);
    free(h);
    return live;
}

KHeap* dc_current_heap(void) {
    if (tls_heap) return tls_heap;
    if (!tls_thread_heap) {
        dc_init();
        pthread_once(&g_key_once, make_key);
        tls_thread_heap = dc_heap_create("thread");
        if (tls_thread_heap) pthread_setspecific(g_thread_heap_key, tls_thread_heap);
    }
    tls_heap = tls_thread_heap;
    return tls_heap;
}

KHeap* dc_heap_enter(KHeap* heap) {
    KHeap* old = tls_heap;
    tls_heap = heap;
    return old;
}

size_t dc_heap_live(const KHeap* h) { return h ? h->live : 0; }
void dc__shared_live_add(long d) {
    atomic_fetch_add_explicit(&g_shared_live, (size_t)d, memory_order_relaxed);
}
size_t dc_shared_live(void) { return atomic_load_explicit(&g_shared_live, memory_order_relaxed); }

// ---------------------------------------------------------------------------
// Chunks e índices
// ---------------------------------------------------------------------------

// Bajo grow_lock: asegura que el chunk del índice existe.
static bool ensure_chunk(Pool* p, uint32_t idx) {
    uint32_t c = idx >> p->chunk_shift;
    if (c >= p->max_chunks) return false;
    if (atomic_load_explicit(&p->meta[c], memory_order_relaxed)) return true;
    size_t slots = (size_t)1 << p->chunk_shift;
    SlotMeta* meta = calloc(slots, sizeof(SlotMeta));
    uint8_t* data = calloc(slots, p->stride);
    if (!meta || !data) { free(meta); free(data); return false; }
    // Publicar con release: quien vea el puntero ve el chunk inicializado.
    atomic_store_explicit(&p->data[c], data, memory_order_release);
    atomic_store_explicit(&p->meta[c], meta, memory_order_release);
    return true;
}

// Bajo grow_lock: un índice libre (lista global o nuevo). 0 si se agotó.
static uint32_t take_index_locked(Pool* p) {
    if (p->global_free) {
        uint32_t idx = p->global_free;
        p->global_free = dc__meta(p, idx)->next_free;
        p->global_free_count--;
        return idx;
    }
    uint32_t idx = atomic_load_explicit(&p->next_index, memory_order_relaxed);
    if (idx > p->max_index) return 0;
    if (!ensure_chunk(p, idx)) return 0;
    atomic_store_explicit(&p->next_index, idx + 1, memory_order_release);
    return idx;
}

static bool cache_push(IndexCache* c, uint32_t idx) {
    if (c->count == c->cap) {
        uint32_t ncap = c->cap ? c->cap * 2 : 64;
        uint32_t* n = realloc(c->idx, ncap * sizeof(uint32_t));
        if (!n) return false;
        c->idx = n; c->cap = ncap;
    }
    c->idx[c->count++] = idx;
    return true;
}

static uint32_t heap_take_index(KHeap* h, Pool* p) {
    IndexCache* c = &h->caches[p->type];
    if (c->count == 0) {
        pthread_mutex_lock(&p->grow_lock); DC_CHAOS_YIELD();
        for (uint32_t i = 0; i < CACHE_REFILL; i++) {
            uint32_t idx = take_index_locked(p);
            if (!idx) break;
            if (!cache_push(c, idx)) {   // sin memoria: devolverlo
                SlotMeta* m = dc__meta(p, idx);
                m->next_free = p->global_free; p->global_free = idx; p->global_free_count++;
                break;
            }
        }
        pthread_mutex_unlock(&p->grow_lock);
        if (c->count == 0) return 0;
    }
    return c->idx[--c->count];
}

static void heap_put_index(KHeap* h, Pool* p, uint32_t idx) {
    IndexCache* c = &h->caches[p->type];
    if (!cache_push(c, idx) || c->count > CACHE_HIGH) {
        pthread_mutex_lock(&p->grow_lock); DC_CHAOS_YIELD();
        if (c->count > CACHE_HIGH) {
            uint32_t keep = c->count / 2;
            for (uint32_t i = keep; i < c->count; i++) {
                SlotMeta* m = dc__meta(p, c->idx[i]);
                m->next_free = p->global_free; p->global_free = c->idx[i]; p->global_free_count++;
            }
            c->count = keep;
        } else {   // no cupo en la caché
            SlotMeta* m = dc__meta(p, idx);
            m->next_free = p->global_free; p->global_free = idx; p->global_free_count++;
        }
        pthread_mutex_unlock(&p->grow_lock);
    }
}

// ---------------------------------------------------------------------------
// Asignar y liberar
// ---------------------------------------------------------------------------

static KValue init_slot(Pool* p, uint32_t idx, bool shared, uint16_t owner, void** out) {
    SlotMeta* m = dc__meta(p, idx);
    uint8_t* slot = dc__slot(p, idx);
    uint32_t gen = DC_ST_GEN(atomic_load_explicit(&m->state, memory_order_relaxed));
    KValue v = kv_make_handle(p->type, shared, gen, idx);
    memset(slot, 0, p->stride);
    memcpy(slot, &v, sizeof v);            // cabecera self (dc__self_of)
    slot[8] = p->type;                     // byte de tipo del objeto (DcObjHeader)
    m->lrefs = shared ? 0 : 1;
    m->next_free = 0;
    uint32_t flags = SLOT_LIVE | (shared ? SLOT_SHARED : 0);
    // release: ningún hilo ve el slot vivo antes de que esté inicializado
    atomic_store_explicit(&m->state, DC_ST_MAKE(gen, flags, owner, shared ? 1 : 0),
                          memory_order_release);
    if (out) *out = slot + 8;
    return v;
}

KValue arena_alloc(uint8_t type, void** out) {
    Pool* p = atomic_load_explicit(&dc_pools[type], memory_order_acquire);
    if (out) *out = NULL;
    if (!p) {
        LOG_ERROR("arena_alloc: tipo %u no registrado", type);
        return KV_NULL;
    }
    KHeap* h = dc_current_heap();
    if (!h) return KV_NULL;
    uint32_t idx = heap_take_index(h, p);
    if (!idx) {
        LOG_ERROR("arena_alloc: el pool %s está lleno (%u objetos)", p->name ? p->name : "?", p->max_index);
        return KV_NULL;
    }
    h->live++;
    h->bytes += p->stride;
    return init_slot(p, idx, false, h->id, out);
}

KValue arena_alloc_shared(uint8_t type, void** out) {
    Pool* p = atomic_load_explicit(&dc_pools[type], memory_order_acquire);
    if (out) *out = NULL;
    if (!p) {
        LOG_ERROR("arena_alloc_shared: tipo %u no registrado", type);
        return KV_NULL;
    }
    pthread_mutex_lock(&p->grow_lock); DC_CHAOS_YIELD();
    uint32_t idx = take_index_locked(p);
    pthread_mutex_unlock(&p->grow_lock);
    if (!idx) {
        LOG_ERROR("arena_alloc_shared: el pool %s está lleno", p->name ? p->name : "?");
        return KV_NULL;
    }
    atomic_fetch_add_explicit(&g_shared_live, 1, memory_order_relaxed);
    return init_slot(p, idx, true, DC_SHARED_HEAP_ID, out);
}

void arena_free(KValue v) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!dc__validate(v, &p, &m, &st)) {
        LOG_WARN("arena_free: handle inválido o ya liberado (tipo %u, índice %u)",
                 kv_handle_type(v), kv_handle_index(v));
        return;
    }
    uint32_t idx = kv_handle_index(v);
    uint32_t flags = DC_ST_FLAGS(st);
    if (flags & SLOT_IMMORTAL) return;
    // Generación + 1 y sin SLOT_LIVE, con release, antes de devolver el índice:
    // un handle viejo deja de validar.
    uint32_t gen = (DC_ST_GEN(st) + 1) & KV_GEN_MASK;
    atomic_store_explicit(&m->state, DC_ST_MAKE(gen, 0, 0, 0), memory_order_release);
    if (flags & SLOT_SHARED) {
        atomic_fetch_sub_explicit(&g_shared_live, 1, memory_order_relaxed);
        pthread_mutex_lock(&p->grow_lock); DC_CHAOS_YIELD();
        m->next_free = p->global_free; p->global_free = idx; p->global_free_count++;
        pthread_mutex_unlock(&p->grow_lock);
        return;
    }
    KHeap* h = dc_current_heap();
    if (h->live) h->live--;
    if (h->bytes >= p->stride) h->bytes -= p->stride;
    heap_put_index(h, p, idx);
}

uint32_t dc_slot_flags(KValue v) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!dc__validate(v, &p, &m, &st)) return 0;
    return DC_ST_FLAGS(st);
}

void dc_slot_add_flags(KValue v, uint32_t flags) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!dc__validate(v, &p, &m, &st)) return;
    atomic_fetch_or_explicit(&m->state, (uint64_t)(flags & 0x1Fu) << DC_ST_FLAGS_SHIFT,
                             memory_order_release);
}

// ---------------------------------------------------------------------------
// Inicio y fin
// ---------------------------------------------------------------------------

void dc__register_builtin_types(void);   // types.c
void dc__numbers_reset(void);            // numbers.c
void dc__shared_reset(void);             // shared.c

static pthread_mutex_t g_init_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic bool g_initialized = false;

void dc_init(void) {
    if (atomic_load_explicit(&g_initialized, memory_order_acquire)) return;
    pthread_mutex_lock(&g_init_lock); DC_CHAOS_YIELD();
    if (!atomic_load_explicit(&g_initialized, memory_order_relaxed)) {
        dc__register_builtin_types();
        atomic_store_explicit(&g_initialized, true, memory_order_release);
    }
    pthread_mutex_unlock(&g_init_lock);
}

_Atomic bool dc__shutting_down = false;

void dc_shutdown(void) {
    pthread_mutex_lock(&g_init_lock); DC_CHAOS_YIELD();
    dc__numbers_reset();
    dc__shared_reset();
    // Lo que sigue vivo (root, inmortales, fugas) libera su memoria propia.
    // dc_release no hace nada mientras tanto: los hijos se liberan en su turno.
    atomic_store(&dc__shutting_down, true);
    for (int t = 0; t < 256; t++) {
        Pool* p = atomic_load(&dc_pools[t]);
        if (!p || !p->destroy) continue;
        uint32_t next = atomic_load(&p->next_index);
        for (uint32_t i = 1; i < next; i++) {
            SlotMeta* m = dc__meta(p, i);
            if (m && (DC_ST_FLAGS(atomic_load(&m->state)) & SLOT_LIVE)) {
                uint8_t* slot = dc__slot(p, i);
                KValue self;
                memcpy(&self, slot, sizeof self);
                p->destroy(slot + 8, self);
            }
        }
    }
    atomic_store(&dc__shutting_down, false);
    pthread_mutex_lock(&g_registry_lock); DC_CHAOS_YIELD();
    for (int t = 0; t < 256; t++) {
        Pool* p = atomic_exchange(&dc_pools[t], NULL);
        if (!p) continue;
        for (uint32_t c = 0; c < p->max_chunks; c++) {
            free(atomic_load(&p->data[c]));
            free(atomic_load(&p->meta[c]));
        }
        free(p->data); free(p->meta);
        pthread_mutex_destroy(&p->grow_lock);
        free((char*)p->name);
        free(p);
    }
    pthread_mutex_unlock(&g_registry_lock);
    // Los heaps vivos se quedan sin pools: el siguiente dc_init vuelve a empezar.
    if (tls_thread_heap) {
        KHeap* h = tls_thread_heap;
        tls_thread_heap = NULL;
        if (tls_heap == h) tls_heap = NULL;
        pthread_setspecific(g_thread_heap_key, NULL);
        heap_id_put(h->id);
        for (int t = 0; t < 256; t++) free(h->caches[t].idx);
        free(h);
    }
    atomic_store_explicit(&g_initialized, false, memory_order_release);
    pthread_mutex_unlock(&g_init_lock);
}

// ---------------------------------------------------------------------------
// Depuración
// ---------------------------------------------------------------------------

void arena_dump(FILE* out) {
    if (!out) out = stdout;
    fprintf(out, "== arena ==\n");
    for (int t = 0; t < 256; t++) {
        Pool* p = atomic_load_explicit(&dc_pools[t], memory_order_acquire);
        if (!p) continue;
        uint32_t next = atomic_load(&p->next_index);
        size_t live = 0, shared = 0;
        for (uint32_t i = 1; i < next; i++) {
            SlotMeta* m = dc__meta(p, i);
            uint64_t st = m ? atomic_load(&m->state) : 0;
            if (DC_ST_FLAGS(st) & SLOT_LIVE) { live++; if (DC_ST_FLAGS(st) & SLOT_SHARED) shared++; }
        }
        fprintf(out, "  [%3d] %-16s slot=%-5u usados=%-8u vivos=%-8zu compartidos=%-6zu libres=%u\n",
                t, p->name ? p->name : "?", p->slot_size, next - 1, live, shared, p->global_free_count);
    }
}

void dc_debug_print(FILE* out, KValue v) {
    if (!out) out = stdout;
    if (!kv_is_handle(v)) {
        fprintf(out, "<inmediato tipo %u>\n", kv_type(v));
        return;
    }
    Pool* p = atomic_load_explicit(&dc_pools[kv_handle_type(v)], memory_order_acquire);
    fprintf(out, "<handle tipo=%u (%s) S=%d gen=%u índice=%u", kv_handle_type(v),
            p && p->name ? p->name : "?", (int)kv_handle_shared(v), kv_handle_gen(v), kv_handle_index(v));
    if (p && kv_handle_index(v) && kv_handle_index(v) < atomic_load(&p->next_index)) {
        SlotMeta* m = dc__meta(p, kv_handle_index(v));
        uint64_t st = atomic_load(&m->state);
        fprintf(out, " | slot: gen=%u flags=%#x dueño=%u srefs=%u lrefs=%u", DC_ST_GEN(st),
                DC_ST_FLAGS(st), DC_ST_OWNER(st), DC_ST_SREFS(st), m->lrefs);
    }
    fprintf(out, ">\n");
}
