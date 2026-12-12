// Fase 6: la tabla y el árbol dan los mismos resultados con las mismas claves.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DataCore.h"

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("dict");
    dc_heap_enter(h);
    KValue dicts[2] = { dc_table_new(4), dc_tree_new() };
    char key[32];
    srand(1234);
    for (int i = 0; i < 20000; i++) {
        int k = rand() % 5000;
        snprintf(key, sizeof key, "k%d", k);
        for (int d = 0; d < 2; d++) assert(dc_dict_insert(dicts[d], dc_entry_new(key, kv_int(i))));
    }
    assert(dc_dict_count(dicts[0]) == dc_dict_count(dicts[1]));
    for (int k = 0; k < 6000; k++) {
        snprintf(key, sizeof key, "k%d", k);
        KValue a = dc_dict_get(dicts[0], key), b = dc_dict_get(dicts[1], key);
        assert(kv_eq(a, b) || (kv_is_null(a) && kv_is_null(b)));
        assert(dc_dict_has(dicts[0], key) == dc_dict_has(dicts[1], key));
    }
    // Celdas: el puntero sigue valiendo al cambiar el valor y al crecer la
    // tabla; la época solo cambia al añadir o quitar claves.
    for (int d = 0; d < 2; d++) {
        KValue* cell = dc_dict_cell(dicts[d], "k7");
        assert(cell && kv_eq(*cell, dc_dict_get(dicts[d], "k7")));
        uint32_t epoch = dc_dict_epoch(dicts[d]);
        assert(dc_dict_put(dicts[d], "k7", kv_int(-1)));
        assert(dc_dict_epoch(dicts[d]) == epoch && dc_dict_cell(dicts[d], "k7") == cell);
        assert(kv_eq(*cell, kv_int(-1)));
        for (int k = 0; k < 3000; k++) {   // claves nuevas: la tabla hace rehash
            snprintf(key, sizeof key, "n%d", k);
            assert(dc_dict_put(dicts[d], key, kv_int(k)));
        }
        assert(dc_dict_epoch(dicts[d]) != epoch && dc_dict_cell(dicts[d], "k7") == cell);
        assert(!dc_dict_cell(dicts[d], "falta"));
    }
    uint32_t before = dc_dict_epoch(dicts[0]);
    assert(dc_table_remove(dicts[0], "k7") && dc_dict_epoch(dicts[0]) != before);
    assert(!dc_dict_cell(dicts[0], "k7"));
    assert(!dc_dict_cell(kv_int(3), "x") && dc_dict_epoch(kv_int(3)) == 0);
    // Un no-diccionario se rechaza limpio
    assert(!dc_dict_put(kv_int(3), "x", kv_int(1)));
    KValue no = dc_string_new("no");
    assert(kv_is_null(dc_dict_get(no, "x")));
    dc_release(no);
    dc_release(dicts[0]);
    dc_release(dicts[1]);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_dict: OK");
    return 0;
}
