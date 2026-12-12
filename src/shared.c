/**
 * @file shared.c
 * @brief dc_share/dc_freeze, SharedMap, SharedArray y root (plan 4.4).
 */
#include "chaos.h"
#include <stdlib.h>
#include <string.h>
#include "shared.h"
#include "dc_hash.h"
#include "logging.h"

// ---------------------------------------------------------------------------
// Contexto de copia: memo local -> compartido (aliasing y ciclos)
// ---------------------------------------------------------------------------

typedef struct { KValue from, to; bool used; } MemoSlot;
struct DcShareCtx { MemoSlot* slots; size_t cap, count; };

static uint64_t ident_hash(KValue v) {
    return kv__mix64(((uint64_t)kv_handle_type(v) << 40) ^ ((uint64_t)kv_handle_gen(v) << 28)
                     ^ kv_handle_index(v));
}

static bool memo_find(struct DcShareCtx* c, KValue from, KValue* to) {
    if (!c->cap) return false;
    size_t i = ident_hash(from) & (c->cap - 1);
    while (c->slots[i].used) {
        if (kv_same(c->slots[i].from, from)) { *to = c->slots[i].to; return true; }
        i = (i + 1) & (c->cap - 1);
    }
    return false;
}

static void memo_put_raw(struct DcShareCtx* c, KValue from, KValue to) {
    size_t i = ident_hash(from) & (c->cap - 1);
    while (c->slots[i].used) i = (i + 1) & (c->cap - 1);
    c->slots[i] = (MemoSlot){ from, to, true };
    c->count++;
}

void dc_share_memo(struct DcShareCtx* c, KValue from, KValue to) {
    if ((c->count + 1) * 2 > c->cap) {
        size_t ncap = c->cap ? c->cap * 2 : 16;
        MemoSlot* old = c->slots;
        size_t ocap = c->cap;
        c->slots = calloc(ncap, sizeof(MemoSlot));
        c->cap = ncap;
        c->count = 0;
        for (size_t i = 0; i < ocap; i++) if (old[i].used) memo_put_raw(c, old[i].from, old[i].to);
        free(old);
    }
    memo_put_raw(c, from, to);
}

KValue dc_share_child(struct DcShareCtx* ctx, KValue v) {
    if (!kv_is_handle(v)) return v;
    uint32_t flags = dc_slot_flags(v);
    if (!flags) return KV_NULL;                         // handle no válido
    if (flags & (SLOT_SHARED | SLOT_IMMORTAL)) { dc_retain(v); return v; }
    KValue done;
    if (memo_find(ctx, v, &done)) { dc_retain(done); return done; }
    Pool* p = atomic_load_explicit(&dc_pools[kv_handle_type(v)], memory_order_acquire);
    if (!p || !p->share) {
        LOG_ERROR("dc_share: el tipo %s no se puede compartir", dc_type_name(kv_handle_type(v)));
        return KV_NULL;
    }
    // La función share asigna la copia, llama a dc_share_memo y copia los hijos.
    // Devuelve una referencia nueva a la copia.
    return p->share(v, ctx);
}

KValue dc_share(KValue v) {
    if (!kv_is_handle(v)) return v;
    struct DcShareCtx ctx = { 0 };
    KValue out = dc_share_child(&ctx, v);
    free(ctx.slots);
    return out;
}

void dc__shared_live_add(long d);   // arena.c

// Mueve una hoja local con lrefs == 1 al heap compartido sin copiarla.
static bool move_leaf(KValue v, KValue* out) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!dc__validate(v, &p, &m, &st)) return false;
    if (DC_ST_FLAGS(st) & (SLOT_SHARED | SLOT_IMMORTAL)) return false;
    if (m->lrefs != 1) return false;
    uint8_t t = kv_handle_type(v);
    if (t != TYPE_STRING && t != TYPE_INT64 && t != TYPE_NUMFL && t != TYPE_TIME &&
        t != TYPE_FUNCTION) return false;
    uint32_t gen = DC_ST_GEN(st);
    uint32_t idx = kv_handle_index(v);
    KValue nv = kv_make_handle(t, true, gen, idx);
    void* obj = arena_get(v);
    memcpy((uint8_t*)obj - 8, &nv, sizeof nv);   // cabecera self
    m->lrefs = 0;
    KHeap* h = dc_current_heap();
    if (h->live) h->live--;
    atomic_store_explicit(&m->state,
        DC_ST_MAKE(gen, SLOT_LIVE | SLOT_SHARED | SLOT_FROZEN, DC_SHARED_HEAP_ID, 1),
        memory_order_release);
    dc__shared_live_add(1);
    *out = nv;
    return true;
}

KValue dc_freeze(KValue v) {
    if (!kv_is_handle(v)) return v;
    KValue moved;
    if (move_leaf(v, &moved)) return moved;
    KValue s = dc_share(v);
    dc_release(v);
    return s;
}

// ---------------------------------------------------------------------------
// Funciones share de los tipos de DataCore
// ---------------------------------------------------------------------------

KValue dc__share_number(KValue v, struct DcShareCtx* ctx) {
    KValue c = dc_num_share(v);
    dc_share_memo(ctx, v, c);
    return c;
}

KValue dc__share_string(KValue v, struct DcShareCtx* ctx) {
    DcString* s;
    KValue c = arena_alloc_shared(TYPE_STRING, (void**)&s);
    if (!s) return KV_NULL;
    atomic_init(&s->obj.type, TYPE_STRING);
    size_t len = dc_string_len(v);
    s->chars = malloc(len + 1);
    if (!s->chars) { dc_release(c); return KV_NULL; }
    memcpy(s->chars, dc_string_chars(v), len);
    s->chars[len] = '\0';
    s->length = len;
    s->capacity = len + 1;
    dc_slot_add_flags(c, SLOT_FROZEN);
    dc_share_memo(ctx, v, c);
    return c;
}

KValue dc__share_time(KValue v, struct DcShareCtx* ctx) {
    DcTime* t;
    KValue c = arena_alloc_shared(TYPE_TIME, (void**)&t);
    if (!t) return KV_NULL;
    atomic_init(&t->obj.type, TYPE_TIME);
    dc_time_get(v, &t->ts);
    dc_slot_add_flags(c, SLOT_FROZEN);
    dc_share_memo(ctx, v, c);
    return c;
}

KValue dc__share_function(KValue v, struct DcShareCtx* ctx) {
    DcFunction* src = arena_get(v);
    DcFunction* f;
    KValue c = arena_alloc_shared(TYPE_FUNCTION, (void**)&f);
    if (!f || !src) return KV_NULL;
    atomic_init(&f->obj.type, TYPE_FUNCTION);
    f->fn = src->fn;
    f->abi = src->abi;
    dc_slot_add_flags(c, SLOT_FROZEN);
    dc_share_memo(ctx, v, c);
    return c;
}

KValue dc__share_user_function(KValue v, struct DcShareCtx* ctx) {
    DcUserFunction* src = arena_get(v);
    DcUserFunction* f;
    KValue c = arena_alloc_shared(TYPE_USER_FUNCTION, (void**)&f);
    if (!f || !src) return KV_NULL;
    atomic_init(&f->obj.type, TYPE_USER_FUNCTION);
    f->bytecode_offset = src->bytecode_offset;
    if (src->param_count > 0 && src->param_names) {
        f->param_names = calloc((size_t)src->param_count, sizeof(char*));
        if (f->param_names) {
            for (int i = 0; i < src->param_count; i++) f->param_names[i] = strdup(src->param_names[i]);
            f->param_count = src->param_count;
        }
    }
    dc_slot_add_flags(c, SLOT_FROZEN);
    dc_share_memo(ctx, v, c);
    return c;
}

KValue dc__share_entry(KValue v, struct DcShareCtx* ctx) {
    DcEntry* src = arena_get(v);
    DcEntry* e;
    KValue c = arena_alloc_shared(TYPE_ENTRY, (void**)&e);
    if (!e || !src) return KV_NULL;
    atomic_init(&e->obj.type, TYPE_ENTRY);
    e->key = strdup(src->key);
    e->hash = src->hash;
    e->height = 1;
    e->value = KV_NULL;
    dc_share_memo(ctx, v, c);
    e->value = dc_share_child(ctx, src->value);
    dc_slot_add_flags(c, SLOT_FROZEN);
    return c;
}

KValue dc__share_array(KValue v, struct DcShareCtx* ctx) {
    DcArray* src = arena_get(v);
    DcArray* a;
    KValue c = arena_alloc_shared(TYPE_ARRAY, (void**)&a);
    if (!a || !src) return KV_NULL;
    atomic_init(&a->obj.type, TYPE_ARRAY);
    dc_share_memo(ctx, v, c);
    uint32_t n = src->length;
    if (n) {
        a->items = malloc(n * sizeof(KValue));
        if (!a->items) { dc_release(c); return KV_NULL; }
        a->capacity = n;
        for (uint32_t i = 0; i < n; i++) {
            a->items[i] = dc_share_child(ctx, src->items[i]);
            a->length = i + 1;
        }
    }
    dc_slot_add_flags(c, SLOT_FROZEN);
    return c;
}

typedef struct { struct DcShareCtx* ctx; KValue dst; } CopyCtx;
static bool copy_into(const char* key, KValue value, void* ud) {
    CopyCtx* cc = ud;
    KValue sv = dc_share_child(cc->ctx, value);
    // dc_entry_new asigna en el heap local: construimos la entrada compartida a mano
    DcEntry* e;
    KValue ev = arena_alloc_shared(TYPE_ENTRY, (void**)&e);
    if (!e) { dc_release(sv); return false; }
    atomic_init(&e->obj.type, TYPE_ENTRY);
    e->key = strdup(key);
    e->hash = dc_hash(key);
    e->height = 1;
    e->value = sv;
    dc_slot_add_flags(ev, SLOT_FROZEN);
    // insertar mientras el contenedor aún no está congelado
    if (kv_handle_type(cc->dst) == TYPE_HASH_TABLE) dc_table_insert(cc->dst, ev);
    else dc_tree_insert(cc->dst, ev);
    return true;
}

KValue dc__share_table(KValue v, struct DcShareCtx* ctx) {
    DcTable* src = arena_get(v);
    DcTable* t;
    KValue c = arena_alloc_shared(TYPE_HASH_TABLE, (void**)&t);
    if (!t || !src) return KV_NULL;
    atomic_init(&t->obj.type, TYPE_HASH_TABLE);
    t->capacity = src->capacity > 1 ? src->capacity : 8;
    t->buckets = calloc(t->capacity, sizeof(DcEntry*));
    if (!t->buckets) { dc_release(c); return KV_NULL; }
    dc_share_memo(ctx, v, c);
    CopyCtx cc = { ctx, c };
    dc_table_foreach(v, copy_into, &cc);
    dc_slot_add_flags(c, SLOT_FROZEN);
    return c;
}

KValue dc__share_tree(KValue v, struct DcShareCtx* ctx) {
    DcTree* t;
    KValue c = arena_alloc_shared(TYPE_AVL_TREE, (void**)&t);
    if (!t) return KV_NULL;
    atomic_init(&t->obj.type, TYPE_AVL_TREE);
    dc_share_memo(ctx, v, c);
    CopyCtx cc = { ctx, c };
    dc_tree_foreach(v, copy_into, &cc);
    dc_slot_add_flags(c, SLOT_FROZEN);
    return c;
}

// ---------------------------------------------------------------------------
// SharedMap
// ---------------------------------------------------------------------------

bool dc_is_smap(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_SHARED_MAP; }

void dc__smap_destroy(void* obj, KValue self) {
    DcSharedMap* m = obj;
    for (uint32_t b = 0; b < m->capacity; b++) {
        SmNode* n = m->buckets[b];
        while (n) {
            SmNode* next = n->next;
            dc_release(n->value);
            free(n->key);
            free(n);
            n = next;
        }
    }
    free(m->buckets);
    m->buckets = NULL;
    pthread_rwlock_destroy(&m->lock);
}

KValue dc_smap_new(void) {
    dc_init();
    DcSharedMap* m;
    KValue v = arena_alloc_shared(TYPE_SHARED_MAP, (void**)&m);
    if (!m) return KV_NULL;
    atomic_init(&m->obj.type, TYPE_SHARED_MAP);
    pthread_rwlock_init(&m->lock, NULL);
    atomic_init(&m->version, 0);
    m->capacity = 16;
    m->buckets = calloc(m->capacity, sizeof(SmNode*));
    if (!m->buckets) { dc_release(v); return KV_NULL; }
    return v;
}

static DcSharedMap* get_smap(KValue v) { return dc_is_smap(v) ? arena_get(v) : NULL; }

static SmNode* sm_find(DcSharedMap* m, const char* key, uint64_t h) {
    for (SmNode* n = m->buckets[h & (m->capacity - 1)]; n; n = n->next)
        if (n->hash == h && strcmp(n->key, key) == 0) return n;
    return NULL;
}

static void sm_grow(DcSharedMap* m) {
    uint32_t ncap = m->capacity * 2;
    SmNode** nb = calloc(ncap, sizeof(SmNode*));
    if (!nb) return;
    for (uint32_t b = 0; b < m->capacity; b++) {
        SmNode* n = m->buckets[b];
        while (n) {
            SmNode* next = n->next;
            uint32_t i = (uint32_t)(n->hash & (ncap - 1));
            n->next = nb[i];
            nb[i] = n;
            n = next;
        }
    }
    free(m->buckets);
    m->buckets = nb;
    m->capacity = ncap;
}

bool dc_smap_put(KValue mv, const char* key, KValue value) {
    DcSharedMap* m = get_smap(mv);
    if (!m || !key) return false;
    // Copiar fuera del candado: no bloquea a los lectores
    KValue sv = dc_share(value);
    if (kv_is_handle(value) && kv_is_null(sv)) return false;
    uint64_t h = dc_hash(key);
    SmNode* fresh = NULL;
    KValue old = KV_NULL;
    pthread_rwlock_wrlock(&m->lock); DC_CHAOS_YIELD();
    SmNode* n = sm_find(m, key, h);
    if (n) {
        old = n->value;
        n->value = sv;
    } else {
        pthread_rwlock_unlock(&m->lock);
        fresh = malloc(sizeof(SmNode));
        char* k = fresh ? strdup(key) : NULL;
        if (!fresh || !k) { free(fresh); dc_release(sv); return false; }
        fresh->key = k;
        fresh->hash = h;
        fresh->value = sv;
        pthread_rwlock_wrlock(&m->lock); DC_CHAOS_YIELD();
        n = sm_find(m, key, h);   // otro escritor pudo insertarla mientras tanto
        if (n) {
            old = n->value;
            n->value = sv;
        } else {
            uint32_t i = (uint32_t)(h & (m->capacity - 1));
            fresh->next = m->buckets[i];
            m->buckets[i] = fresh;
            m->count++;
            fresh = NULL;
            if (m->count * 4 > m->capacity * 3) sm_grow(m);
        }
    }
    atomic_fetch_add_explicit(&m->version, 1, memory_order_release);
    pthread_rwlock_unlock(&m->lock);
    // Soltar fuera del candado (puede destruir)
    if (fresh) { free(fresh->key); free(fresh); }
    dc_release(old);
    return true;
}

KValue dc_smap_get(KValue mv, const char* key) {
    DcSharedMap* m = get_smap(mv);
    if (!m || !key) return KV_NULL;
    uint64_t h = dc_hash(key);
    pthread_rwlock_rdlock(&m->lock); DC_CHAOS_YIELD();
    SmNode* n = sm_find(m, key, h);
    KValue v = n ? n->value : KV_NULL;
    dc_retain(v);   // antes de soltar el candado
    pthread_rwlock_unlock(&m->lock);
    return v;
}

KValue dc_smap_peek(KValue mv, const char* key) {
    DcSharedMap* m = get_smap(mv);
    if (!m || !key) return KV_NULL;
    uint64_t h = dc_hash(key);
    pthread_rwlock_rdlock(&m->lock); DC_CHAOS_YIELD();
    SmNode* n = sm_find(m, key, h);
    KValue v = n ? n->value : KV_NULL;
    pthread_rwlock_unlock(&m->lock);
    return v;
}

bool dc_smap_has(KValue mv, const char* key) {
    DcSharedMap* m = get_smap(mv);
    if (!m || !key) return false;
    uint64_t h = dc_hash(key);
    pthread_rwlock_rdlock(&m->lock); DC_CHAOS_YIELD();
    bool has = sm_find(m, key, h) != NULL;
    pthread_rwlock_unlock(&m->lock);
    return has;
}

bool dc_smap_remove(KValue mv, const char* key) {
    DcSharedMap* m = get_smap(mv);
    if (!m || !key) return false;
    uint64_t h = dc_hash(key);
    SmNode* gone = NULL;
    pthread_rwlock_wrlock(&m->lock); DC_CHAOS_YIELD();
    for (SmNode** pp = &m->buckets[h & (m->capacity - 1)]; *pp; pp = &(*pp)->next) {
        if ((*pp)->hash == h && strcmp((*pp)->key, key) == 0) {
            gone = *pp;
            *pp = gone->next;
            m->count--;
            atomic_fetch_add_explicit(&m->version, 1, memory_order_release);
            break;
        }
    }
    pthread_rwlock_unlock(&m->lock);
    if (!gone) return false;
    dc_release(gone->value);
    free(gone->key);
    free(gone);
    return true;
}

uint32_t dc_smap_count(KValue mv) {
    DcSharedMap* m = get_smap(mv);
    if (!m) return 0;
    pthread_rwlock_rdlock(&m->lock); DC_CHAOS_YIELD();
    uint32_t n = m->count;
    pthread_rwlock_unlock(&m->lock);
    return n;
}

uint64_t dc_smap_version(KValue mv) {
    DcSharedMap* m = get_smap(mv);
    return m ? atomic_load_explicit(&m->version, memory_order_acquire) : 0;
}

void dc_smap_foreach(KValue mv, DcEntryVisitor fn, void* ud) {
    DcSharedMap* m = get_smap(mv);
    if (!m || !fn) return;
    pthread_rwlock_rdlock(&m->lock); DC_CHAOS_YIELD();
    for (uint32_t b = 0; b < m->capacity; b++)
        for (SmNode* n = m->buckets[b]; n; n = n->next)
            if (!fn(n->key, n->value, ud)) goto done;
done:
    pthread_rwlock_unlock(&m->lock);
}

// ---------------------------------------------------------------------------
// SharedArray
// ---------------------------------------------------------------------------

bool dc_is_sarray(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_SHARED_ARRAY; }

void dc__sarray_destroy(void* obj, KValue self) {
    DcSharedArray* a = obj;
    for (uint32_t i = 0; i < a->length; i++) dc_release(a->items[i]);
    free(a->items);
    a->items = NULL;
    pthread_rwlock_destroy(&a->lock);
}

KValue dc_sarray_new(void) {
    dc_init();
    DcSharedArray* a;
    KValue v = arena_alloc_shared(TYPE_SHARED_ARRAY, (void**)&a);
    if (!a) return KV_NULL;
    atomic_init(&a->obj.type, TYPE_SHARED_ARRAY);
    pthread_rwlock_init(&a->lock, NULL);
    return v;
}

static DcSharedArray* get_sarray(KValue v) { return dc_is_sarray(v) ? arena_get(v) : NULL; }

bool dc_sarray_push(KValue av, KValue value) {
    DcSharedArray* a = get_sarray(av);
    if (!a) return false;
    KValue sv = dc_share(value);
    if (kv_is_handle(value) && kv_is_null(sv)) return false;
    pthread_rwlock_wrlock(&a->lock); DC_CHAOS_YIELD();
    if (a->length == a->capacity) {
        uint32_t ncap = a->capacity ? a->capacity * 2 : 8;
        KValue* n = realloc(a->items, ncap * sizeof(KValue));
        if (!n) { pthread_rwlock_unlock(&a->lock); dc_release(sv); return false; }
        a->items = n;
        a->capacity = ncap;
    }
    a->items[a->length++] = sv;
    pthread_rwlock_unlock(&a->lock);
    return true;
}

KValue dc_sarray_get(KValue av, int64_t index) {
    DcSharedArray* a = get_sarray(av);
    if (!a) return KV_NULL;
    pthread_rwlock_rdlock(&a->lock); DC_CHAOS_YIELD();
    if (index < 0) index += a->length;
    KValue v = (index >= 0 && index < (int64_t)a->length) ? a->items[index] : KV_NULL;
    dc_retain(v);
    pthread_rwlock_unlock(&a->lock);
    return v;
}

bool dc_sarray_set(KValue av, int64_t index, KValue value) {
    DcSharedArray* a = get_sarray(av);
    if (!a) return false;
    KValue sv = dc_share(value);
    pthread_rwlock_wrlock(&a->lock); DC_CHAOS_YIELD();
    if (index < 0) index += a->length;
    if (index < 0 || index >= (int64_t)a->length) {
        pthread_rwlock_unlock(&a->lock);
        dc_release(sv);
        return false;
    }
    KValue old = a->items[index];
    a->items[index] = sv;
    pthread_rwlock_unlock(&a->lock);
    dc_release(old);
    return true;
}

KValue dc_sarray_pop(KValue av) {
    DcSharedArray* a = get_sarray(av);
    if (!a) return KV_NULL;
    pthread_rwlock_wrlock(&a->lock); DC_CHAOS_YIELD();
    KValue v = a->length ? a->items[--a->length] : KV_NULL;
    pthread_rwlock_unlock(&a->lock);
    return v;
}

uint32_t dc_sarray_len(KValue av) {
    DcSharedArray* a = get_sarray(av);
    if (!a) return 0;
    pthread_rwlock_rdlock(&a->lock); DC_CHAOS_YIELD();
    uint32_t n = a->length;
    pthread_rwlock_unlock(&a->lock);
    return n;
}

// ---------------------------------------------------------------------------
// root
// ---------------------------------------------------------------------------

static KValue g_root;
static pthread_mutex_t g_root_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic bool g_root_ready = false;

KValue dc_root(void) {
    if (atomic_load_explicit(&g_root_ready, memory_order_acquire)) return g_root;
    pthread_mutex_lock(&g_root_lock); DC_CHAOS_YIELD();
    if (!atomic_load_explicit(&g_root_ready, memory_order_relaxed)) {
        g_root = dc_smap_new();
        dc_make_immortal(g_root);
        atomic_store_explicit(&g_root_ready, true, memory_order_release);
    }
    pthread_mutex_unlock(&g_root_lock);
    return g_root;
}

void dc__shared_reset(void) {
    atomic_store_explicit(&g_root_ready, false, memory_order_release);
}
