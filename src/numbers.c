/**
 * @file numbers.c
 * @brief Arena de números (plan 5.5): enteros que no caben como inmediato
 * (TYPE_INT64) y, en ID32, los double (TYPE_NUMFL). Cada heap asigna los
 * suyos sin candados (caché de índices del heap); los números son
 * inmutables, así que compartir uno es copiarlo congelado.
 */
#include <math.h>
#include "obj.h"
#include "logging.h"

// Constantes frecuentes como slots inmortales (solo se usan si los double
// van a la arena, es decir en ID32).
static KValue g_const_zero, g_const_one, g_const_minus_one;
static _Atomic bool g_consts_ready = false;

void dc__numbers_init(void) {
    DcDouble* d;
    g_const_zero = arena_alloc_shared(TYPE_NUMFL, (void**)&d);
    if (d) { atomic_init(&d->obj.type, TYPE_NUMFL); d->value = 0.0; }
    dc_slot_add_flags(g_const_zero, SLOT_FROZEN | SLOT_IMMORTAL);
    g_const_one = arena_alloc_shared(TYPE_NUMFL, (void**)&d);
    if (d) { atomic_init(&d->obj.type, TYPE_NUMFL); d->value = 1.0; }
    dc_slot_add_flags(g_const_one, SLOT_FROZEN | SLOT_IMMORTAL);
    g_const_minus_one = arena_alloc_shared(TYPE_NUMFL, (void**)&d);
    if (d) { atomic_init(&d->obj.type, TYPE_NUMFL); d->value = -1.0; }
    dc_slot_add_flags(g_const_minus_one, SLOT_FROZEN | SLOT_IMMORTAL);
    atomic_store_explicit(&g_consts_ready, true, memory_order_release);
}

void dc__numbers_reset(void) {
    atomic_store_explicit(&g_consts_ready, false, memory_order_release);
}

KValue dc_num_box_int64(int64_t i) {
    dc_init();
    DcInt64* n;
    KValue v = arena_alloc(TYPE_INT64, (void**)&n);
    if (!n) return KV_NULL;
    atomic_init(&n->obj.type, TYPE_NUM);
    n->value = i;
    return v;
}

KValue dc_num_box_double(double d) {
    dc_init();
    if (d != d) d = NAN;   // NaN canónico
    if (atomic_load_explicit(&g_consts_ready, memory_order_acquire) && !signbit(d)) {
        if (d == 0.0) return g_const_zero;
        if (d == 1.0) return g_const_one;
    }
    if (d == -1.0 && atomic_load_explicit(&g_consts_ready, memory_order_acquire)) return g_const_minus_one;
    DcDouble* n;
    KValue v = arena_alloc(TYPE_NUMFL, (void**)&n);
    if (!n) return KV_NULL;
    atomic_init(&n->obj.type, TYPE_NUMFL);
    n->value = d;
    return v;
}

int64_t dc_num_unbox_int64(KValue v) {
    DcInt64* n = arena_get(v);
    return n ? n->value : 0;
}

double dc_num_unbox_double(KValue v) {
    DcDouble* n = arena_get(v);
    return n ? n->value : 0.0;
}

KValue dc_num_share(KValue v) {
    if (!kv_is_handle(v)) return v;
    uint8_t t = kv_handle_type(v);
    if (t != TYPE_INT64 && t != TYPE_NUMFL) return KV_NULL;
    uint32_t flags = dc_slot_flags(v);
    if (flags & (SLOT_SHARED | SLOT_IMMORTAL)) {   // ya es compartido: otra referencia
        dc_retain(v);
        return v;
    }
    KValue copy;
    if (t == TYPE_INT64) {
        DcInt64* n;
        copy = arena_alloc_shared(TYPE_INT64, (void**)&n);
        if (!n) return KV_NULL;
        atomic_init(&n->obj.type, TYPE_NUM);
        n->value = dc_num_unbox_int64(v);
    } else {
        DcDouble* n;
        copy = arena_alloc_shared(TYPE_NUMFL, (void**)&n);
        if (!n) return KV_NULL;
        atomic_init(&n->obj.type, TYPE_NUMFL);
        n->value = dc_num_unbox_double(v);
    }
    dc_slot_add_flags(copy, SLOT_FROZEN);
    return copy;
}
