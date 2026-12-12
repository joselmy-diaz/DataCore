/**
 * @file refcount.c
 * @brief dc_retain, dc_release y dc_try_retain (plan 4.2 y 4.3).
 *
 * Orden de memoria:
 *  - retain compartido teniendo ya una referencia: fetch_add relaxed.
 *  - try_retain: bucle CAS acq_rel que comprueba SLOT_LIVE y generación y
 *    suma 1 a srefs en la misma palabra.
 *  - release compartido: fetch_sub release; si era el último,
 *    atomic_thread_fence(acquire) y destruir.
 *  - Local: lrefs normales; solo el dueño los toca.
 */
#include "chaos.h"
#include <pthread.h>
#include <stdlib.h>
#include "arena.h"
#include "logging.h"

// Pila de objetos por destruir del hilo: la destrucción de un contenedor
// suelta a sus hijos, que se apilan aquí en vez de recursar.
typedef struct { KValue* items; size_t count, cap; bool draining; } DestroyStack;
static _Thread_local DestroyStack tls_destroy;
static pthread_key_t  g_destroy_key;
static pthread_once_t g_destroy_once = PTHREAD_ONCE_INIT;

// Al terminar el hilo se libera su pila de destrucción.
static void destroy_stack_dtor(void* p) { free(p); }
static void make_destroy_key(void) { pthread_key_create(&g_destroy_key, destroy_stack_dtor); }

static void destroy_now(KValue v) {
    Pool* p = atomic_load_explicit(&dc_pools[kv_handle_type(v)], memory_order_acquire);
    if (!p) return;
    void* obj = arena_get_unchecked(v);
    if (obj && p->destroy) p->destroy(obj, v);
    arena_free(v);
}

static void schedule_destroy(KValue v) {
    DestroyStack* ds = &tls_destroy;
    if (ds->count == ds->cap) {
        size_t ncap = ds->cap ? ds->cap * 2 : 64;
        KValue* n = realloc(ds->items, ncap * sizeof(KValue));
        if (!n) {   // sin memoria: destruir recursivamente como último recurso
            destroy_now(v);
            return;
        }
        if (!ds->items) pthread_once(&g_destroy_once, make_destroy_key);
        ds->items = n; ds->cap = ncap;
        pthread_setspecific(g_destroy_key, n);
    }
    ds->items[ds->count++] = v;
    if (ds->draining) return;
    ds->draining = true;
    while (ds->count) {
        KValue x = ds->items[--ds->count];
        destroy_now(x);
    }
    ds->draining = false;
    if (ds->cap > 4096) {   // no retener memoria tras un borrado enorme
        free(ds->items);
        ds->items = NULL; ds->cap = 0;
        pthread_setspecific(g_destroy_key, NULL);
    }
}

static inline bool lookup(KValue v, Pool** p, SlotMeta** m, uint64_t* st) {
    return dc__validate(v, p, m, st);
}

#ifndef NDEBUG
static inline void check_owner(KValue v, uint64_t st) {
    if (!dc_owner_checks_enabled()) return;
    uint16_t cur = tls_heap ? tls_heap->id : 0xFFFF;
    if (DC_ST_OWNER(st) != cur) dc__owner_violation(v, DC_ST_OWNER(st), cur);
}
#else
#define check_owner(v, st) ((void)0)
#endif

void dc_retain(KValue v) {
    if (!kv_is_handle(v)) return;
    Pool* p; SlotMeta* m; uint64_t st;
    if (!lookup(v, &p, &m, &st)) {
        LOG_WARN("dc_retain: handle inválido (tipo %u, índice %u)", kv_handle_type(v), kv_handle_index(v));
        return;
    }
    uint32_t flags = DC_ST_FLAGS(st);
    if (flags & SLOT_IMMORTAL) return;
    if (flags & SLOT_SHARED) {
        atomic_fetch_add_explicit(&m->state, 1, memory_order_relaxed);
        return;
    }
    check_owner(v, st);
    m->lrefs++;
}

extern _Atomic bool dc__shutting_down;   // arena.c

void dc_release(KValue v) {
    if (!kv_is_handle(v)) return;
    if (atomic_load_explicit(&dc__shutting_down, memory_order_relaxed)) return;
    Pool* p; SlotMeta* m; uint64_t st;
    if (!lookup(v, &p, &m, &st)) {
        LOG_WARN("dc_release: handle inválido o ya liberado (tipo %u, índice %u)",
                 kv_handle_type(v), kv_handle_index(v));
        return;
    }
    uint32_t flags = DC_ST_FLAGS(st);
    if (flags & SLOT_IMMORTAL) return;
    if (flags & SLOT_SHARED) {
        uint64_t prev = atomic_fetch_sub_explicit(&m->state, 1, memory_order_release);
        if (DC_ST_SREFS(prev) == 1) {
            atomic_thread_fence(memory_order_acquire);
            schedule_destroy(v);
        } else if (DC_ST_SREFS(prev) == 0) {
            LOG_ERROR("dc_release: srefs ya era 0 (tipo %u, índice %u)", kv_handle_type(v), kv_handle_index(v));
            abort();
        }
        return;
    }
    check_owner(v, st);
    if (m->lrefs == 0) {
        LOG_ERROR("dc_release: lrefs ya era 0 (tipo %u, índice %u)", kv_handle_type(v), kv_handle_index(v));
        return;
    }
    if (--m->lrefs == 0) schedule_destroy(v);
}

bool dc_try_retain(KValue v) {
    if (!kv_is_handle(v)) return true;    // los inmediatos siempre "existen"
    Pool* p = atomic_load_explicit(&dc_pools[kv_handle_type(v)], memory_order_acquire);
    if (!p) return false;
    uint32_t idx = kv_handle_index(v);
    if (idx == 0 || idx >= atomic_load_explicit(&p->next_index, memory_order_acquire)) return false;
    SlotMeta* m = dc__meta(p, idx);
    if (!m) return false;
    uint64_t st = atomic_load_explicit(&m->state, memory_order_acquire);
    for (;;) {
        uint32_t flags = DC_ST_FLAGS(st);
        if (!(flags & SLOT_LIVE) || DC_ST_GEN(st) != kv_handle_gen(v)) return false;
        if (flags & SLOT_IMMORTAL) return true;
        if (!(flags & SLOT_SHARED)) {
            check_owner(v, st);
            m->lrefs++;
            return true;
        }
        if (DC_ST_SREFS(st) == 0) return false;          // se está destruyendo
        if (DC_ST_SREFS(st) == DC_ST_SREFS_MASK) return false;
        DC_CHAOS_YIELD();
        if (atomic_compare_exchange_weak_explicit(&m->state, &st, st + 1,
                                                  memory_order_acq_rel, memory_order_acquire))
            return true;
    }
}

void dc_make_immortal(KValue v) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!lookup(v, &p, &m, &st)) return;
    atomic_fetch_or_explicit(&m->state, (uint64_t)SLOT_IMMORTAL << DC_ST_FLAGS_SHIFT, memory_order_release);
}

uint32_t dc_refcount(KValue v) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!lookup(v, &p, &m, &st)) return 0;
    return (DC_ST_FLAGS(st) & SLOT_SHARED) ? DC_ST_SREFS(st) : m->lrefs;
}
