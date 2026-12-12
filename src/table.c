/**
 * @file table.c
 * @brief Tabla hash con encadenamiento (plan fase 6). Corrige la inserción
 * vieja, que sobrescribía la cabeza del bucket al recorrer la cadena.
 */
#include <stdlib.h>
#include <string.h>
#include "structure.h"
#include "dc_hash.h"
#include "logging.h"

bool dc_is_table(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_HASH_TABLE; }

void dc__table_destroy(void* obj, KValue self) {
    DcTable* t = obj;
    for (uint32_t b = 0; b < t->capacity; b++) {
        DcEntry* e = t->buckets[b];
        while (e) {
            DcEntry* next = e->next;
            e->next = NULL;
            dc_release(dc__self_of(e));
            e = next;
        }
    }
    free(t->buckets);
    t->buckets = NULL;
    t->count = t->capacity = 0;
}

static uint32_t pow2(size_t n) {
    uint32_t c = 8;
    while (c < n && c < (1u << 30)) c <<= 1;
    return c;
}

KValue dc_table_new(size_t capacity) {
    dc_init();
    DcTable* t;
    KValue v = arena_alloc(TYPE_HASH_TABLE, (void**)&t);
    if (!t) return KV_NULL;
    atomic_init(&t->obj.type, TYPE_HASH_TABLE);
    // capacidad 1 permitida (tests de colisiones); si no, potencia de 2 >= 8
    t->capacity = capacity == 1 ? 1 : pow2(capacity);
    t->buckets = calloc(t->capacity, sizeof(DcEntry*));
    if (!t->buckets) { dc_release(v); return KV_NULL; }
    return v;
}

static DcTable* get_table(KValue v) { return dc_is_table(v) ? arena_get(v) : NULL; }

static bool rehash(DcTable* t, uint32_t ncap) {
    DcEntry** nb = calloc(ncap, sizeof(DcEntry*));
    if (!nb) return false;
    for (uint32_t b = 0; b < t->capacity; b++) {
        DcEntry* e = t->buckets[b];
        while (e) {
            DcEntry* next = e->next;
            uint32_t i = (uint32_t)(e->hash & (ncap - 1));
            e->next = nb[i];
            nb[i] = e;
            e = next;
        }
    }
    free(t->buckets);
    t->buckets = nb;
    t->capacity = ncap;
    return true;
}

bool dc_table_insert(KValue tv, KValue entry) {
    if (!dc_is_table(tv) || !kv_is_handle(entry) || kv_handle_type(entry) != TYPE_ENTRY) {
        dc_release(entry);
        return false;
    }
    if (dc_slot_flags(tv) & SLOT_FROZEN) {
        LOG_ERROR("dc_table_insert: la tabla está congelada");
        dc_release(entry);
        return false;
    }
    DcTable* t = arena_get(tv);
    DcEntry* e = arena_get(entry);
    if (!t || !e) { dc_release(entry); return false; }
    uint32_t i = (uint32_t)(e->hash & (t->capacity - 1));
    // Avanza un puntero al campo next: nunca sobrescribe la cabeza del bucket
    for (DcEntry** pp = &t->buckets[i]; *pp; pp = &(*pp)->next) {
        DcEntry* cur = *pp;
        if (cur->hash == e->hash && strcmp(cur->key, e->key) == 0) {
            // Clave repetida: reemplazar el valor y soltar la entrada nueva
            KValue nv = e->value;
            dc_retain(nv);
            KValue old = cur->value;
            cur->value = nv;
            dc_release(entry);
            dc_release(old);
            return true;
        }
    }
    e->next = t->buckets[i];
    t->buckets[i] = e;
    t->count++;
    t->epoch++;
    // Rehash al 75 % (la tabla de capacidad 1 crece igual)
    if ((uint64_t)t->count * 4 > (uint64_t)t->capacity * 3 && t->capacity < (1u << 30) && t->capacity > 1)
        rehash(t, t->capacity * 2);
    return true;
}

static DcEntry* find(DcTable* t, const char* key) {
    if (!t || !key) return NULL;
    uint64_t h = dc_hash(key);
    for (DcEntry* e = t->buckets[h & (t->capacity - 1)]; e; e = e->next)
        if (e->hash == h && strcmp(e->key, key) == 0) return e;
    return NULL;
}

KValue dc_table_get(KValue tv, const char* key) {
    DcEntry* e = find(get_table(tv), key);
    return e ? e->value : KV_NULL;
}

bool dc_table_has(KValue tv, const char* key) { return find(get_table(tv), key) != NULL; }

KValue* dc_table_cell(KValue tv, const char* key) {
    DcEntry* e = find(get_table(tv), key);
    return e ? &e->value : NULL;
}

uint32_t dc_table_epoch(KValue tv) {
    DcTable* t = get_table(tv);
    return t ? t->epoch : 0;
}

bool dc_table_remove(KValue tv, const char* key) {
    if (!dc_is_table(tv) || !key) return false;
    if (dc_slot_flags(tv) & SLOT_FROZEN) {
        LOG_ERROR("dc_table_remove: la tabla está congelada");
        return false;
    }
    DcTable* t = arena_get(tv);
    uint64_t h = dc_hash(key);
    for (DcEntry** pp = &t->buckets[h & (t->capacity - 1)]; *pp; pp = &(*pp)->next) {
        DcEntry* e = *pp;
        if (e->hash == h && strcmp(e->key, key) == 0) {
            *pp = e->next;
            e->next = NULL;
            t->count--;
            t->epoch++;
            dc_release(dc__self_of(e));
            return true;
        }
    }
    return false;
}

uint32_t dc_table_count(KValue tv) {
    DcTable* t = get_table(tv);
    return t ? t->count : 0;
}

void dc_table_foreach(KValue tv, DcEntryVisitor fn, void* ud) {
    DcTable* t = get_table(tv);
    if (!t || !fn) return;
    for (uint32_t b = 0; b < t->capacity; b++)
        for (DcEntry* e = t->buckets[b]; e; e = e->next)
            if (!fn(e->key, e->value, ud)) return;
}
