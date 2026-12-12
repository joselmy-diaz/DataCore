/**
 * @file array.c
 * @brief Array denso de KValue (plan fase 6).
 */
#include <stdlib.h>
#include <string.h>
#include "structure.h"
#include "logging.h"

bool dc_is_array(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_ARRAY; }

void dc__array_destroy(void* obj, KValue self) {
    DcArray* a = obj;
    for (uint32_t i = 0; i < a->length; i++) dc_release(a->items[i]);
    free(a->items);
    a->items = NULL;
    a->length = a->capacity = 0;
}

KValue dc_array_new(size_t capacity) {
    dc_init();
    DcArray* a;
    KValue v = arena_alloc(TYPE_ARRAY, (void**)&a);
    if (!a) return KV_NULL;
    atomic_init(&a->obj.type, TYPE_ARRAY);
    if (capacity > UINT32_MAX) capacity = UINT32_MAX;
    if (capacity) {
        a->items = malloc(capacity * sizeof(KValue));
        if (!a->items) { dc_release(v); return KV_NULL; }
        a->capacity = (uint32_t)capacity;
    }
    return v;
}

static DcArray* get_array(KValue v) {
    return dc_is_array(v) ? arena_get(v) : NULL;
}

static DcArray* get_writable(KValue v, const char* fn) {
    if (!dc_is_array(v)) return NULL;
    if (dc_slot_flags(v) & SLOT_FROZEN) {
        LOG_ERROR("%s: el array está congelado", fn);
        return NULL;
    }
    return arena_get(v);
}

static bool grow(DcArray* a, uint32_t need) {
    if (need <= a->capacity) return true;
    uint64_t cap = a->capacity ? a->capacity : 4;
    while (cap < need) cap *= 2;
    if (cap > UINT32_MAX) cap = UINT32_MAX;
    KValue* n = realloc(a->items, (size_t)cap * sizeof(KValue));
    if (!n) return false;
    a->items = n;
    a->capacity = (uint32_t)cap;
    return true;
}

// Índice normalizado: negativos desde el final. -1 si fuera de [0, limit).
static int64_t norm(int64_t index, uint32_t limit) {
    if (index < 0) index += limit;
    if (index < 0 || index >= (int64_t)limit) return -1;
    return index;
}

uint32_t dc_array_len(KValue v) {
    DcArray* a = get_array(v);
    return a ? a->length : 0;
}

bool dc_array_push(KValue v, KValue value) {
    DcArray* a = get_writable(v, "dc_array_push");
    if (!a || a->length == UINT32_MAX || !grow(a, a->length + 1)) return false;
    dc_retain(value);
    a->items[a->length++] = value;
    return true;
}

bool dc_array_insert_at(KValue v, int64_t index, KValue value) {
    DcArray* a = get_writable(v, "dc_array_insert_at");
    if (!a) return false;
    // se puede insertar en [0, length]; negativos cuentan desde length
    if (index < 0) index += (int64_t)a->length + 1;
    if (index < 0 || index > (int64_t)a->length) return false;
    if (a->length == UINT32_MAX || !grow(a, a->length + 1)) return false;
    memmove(&a->items[index + 1], &a->items[index], (a->length - (size_t)index) * sizeof(KValue));
    dc_retain(value);
    a->items[index] = value;
    a->length++;
    return true;
}

KValue dc_array_get(KValue v, int64_t index) {
    DcArray* a = get_array(v);
    if (!a) return KV_NULL;
    int64_t i = norm(index, a->length);
    return i < 0 ? KV_NULL : a->items[i];
}

bool dc_array_set(KValue v, int64_t index, KValue value) {
    DcArray* a = get_writable(v, "dc_array_set");
    if (!a) return false;
    int64_t i = norm(index, a->length);
    if (i < 0) return false;
    dc_retain(value);
    KValue old = a->items[i];
    a->items[i] = value;
    dc_release(old);
    return true;
}

KValue dc_array_remove(KValue v, int64_t index) {
    DcArray* a = get_writable(v, "dc_array_remove");
    if (!a) return KV_NULL;
    int64_t i = norm(index, a->length);
    if (i < 0) return KV_NULL;
    KValue out = a->items[i];
    memmove(&a->items[i], &a->items[i + 1], (a->length - (size_t)i - 1) * sizeof(KValue));
    a->length--;
    return out;   // la referencia pasa al que llama
}

KValue dc_array_pop(KValue v) {
    DcArray* a = get_writable(v, "dc_array_pop");
    if (!a || a->length == 0) return KV_NULL;
    return a->items[--a->length];
}

void dc_array_clear(KValue v) {
    DcArray* a = get_writable(v, "dc_array_clear");
    if (!a) return;
    uint32_t n = a->length;
    KValue* items = a->items;
    a->length = 0;
    for (uint32_t i = 0; i < n; i++) dc_release(items[i]);
}
