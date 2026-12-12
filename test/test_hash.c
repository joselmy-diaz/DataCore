// Fase 6: tabla hash.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "DataCore.h"

static bool count_cb(const char* key, KValue v, void* ud) {
    int* seen = ud;
    int i = (int)kv_to_int64(v);
    seen[i]++;
    return true;
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("hash");
    dc_heap_enter(h);
    char key[32];

    // Colisiones forzadas con capacidad 1: todo en un bucket
    KValue t1 = dc_table_new(1);
    for (int i = 0; i < 300; i++) {
        snprintf(key, sizeof key, "k%d", i);
        assert(dc_table_insert(t1, dc_entry_new(key, kv_int(i))));
    }
    assert(dc_table_count(t1) == 300);
    for (int i = 0; i < 300; i++) {
        snprintf(key, sizeof key, "k%d", i);
        assert(kv_to_int64(dc_table_get(t1, key)) == i);
    }
    assert(dc_table_remove(t1, "k150") && !dc_table_has(t1, "k150") && dc_table_count(t1) == 299);
    assert(dc_table_has(t1, "k149") && dc_table_has(t1, "k151"));

    // Reemplazo de claves: no crece y suelta el valor viejo
    KValue v1 = dc_string_new("viejo");
    assert(dc_table_insert(t1, dc_entry_new("dup", v1)));
    assert(dc_refcount(v1) == 2);
    assert(dc_table_insert(t1, dc_entry_new("dup", kv_int(5))));
    assert(dc_table_count(t1) == 300 && kv_to_int64(dc_table_get(t1, "dup")) == 5);
    assert(dc_refcount(v1) == 1);
    dc_release(v1);

    // Rehash con 100 000 claves
    KValue t = dc_table_new(8);
    for (int i = 0; i < 100000; i++) {
        snprintf(key, sizeof key, "key-%d", i);
        assert(dc_dict_put(t, key, kv_int(i)));
    }
    assert(dc_table_count(t) == 100000);
    DcTable* tp = arena_get(t);
    assert(tp->capacity >= 100000 * 4 / 3 && (tp->capacity & (tp->capacity - 1)) == 0);
    for (int i = 0; i < 100000; i++) {
        snprintf(key, sizeof key, "key-%d", i);
        assert(kv_to_int64(dc_dict_get(t, key)) == i);
    }
    assert(kv_is_null(dc_table_get(t, "no-existe")));

    // foreachTH visita cada entrada una vez
    static int seen[100000];
    dc_table_foreach(t, count_cb, seen);
    for (int i = 0; i < 100000; i++) assert(seen[i] == 1);

    // congelada
    dc_slot_add_flags(t1, SLOT_FROZEN);
    assert(!dc_table_insert(t1, dc_entry_new("z", kv_int(1))) && !dc_table_remove(t1, "k1"));

    dc_release(t);
    dc_release(t1);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_hash: OK");
    return 0;
}
