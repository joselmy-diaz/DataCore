// Fase 6: array denso.
#include <assert.h>
#include <stdio.h>
#include "DataCore.h"

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("array");
    dc_heap_enter(h);

    // 10 000 inserciones
    KValue a = dc_array_new(0);
    assert(dc_is_array(a) && kv_type(a) == TYPE_ARRAY);
    for (int i = 0; i < 10000; i++) assert(dc_array_push(a, kv_int(i)));
    assert(dc_array_len(a) == 10000);
    for (int i = 0; i < 10000; i++) assert(kv_to_int64(dc_array_get(a, i)) == i);

    // Índices negativos
    assert(kv_to_int64(dc_array_get(a, -1)) == 9999);
    assert(kv_to_int64(dc_array_get(a, -10000)) == 0);

    // Fuera de rango
    assert(kv_is_null(dc_array_get(a, 10000)));
    assert(kv_is_null(dc_array_get(a, -10001)));
    assert(kv_is_null(dc_array_get(KV_NULL, 0)));
    assert(!dc_array_set(a, 10000, kv_int(1)));
    assert(kv_is_null(dc_array_remove(a, 20000)));

    // removeArray(0) repetido mantiene el orden (semántica de cola)
    for (int i = 0; i < 5000; i++) {
        KValue x = dc_array_remove(a, 0);
        assert(kv_to_int64(x) == i);
        dc_release(x);
    }
    assert(dc_array_len(a) == 5000 && kv_to_int64(dc_array_get(a, 0)) == 5000);
    // quitar del medio desplaza: los índices siguen correspondiendo
    KValue mid = dc_array_remove(a, 10);
    assert(kv_to_int64(mid) == 5010 && kv_to_int64(dc_array_get(a, 10)) == 5011);
    // un insert después no pisa a nadie
    assert(dc_array_push(a, kv_int(-5)));
    assert(kv_to_int64(dc_array_get(a, -1)) == -5 && kv_to_int64(dc_array_get(a, 10)) == 5011);
    assert(dc_array_insert_at(a, 0, kv_int(77)) && kv_to_int64(dc_array_get(a, 0)) == 77);
    assert(dc_array_insert_at(a, -1, kv_int(88)) && kv_to_int64(dc_array_get(a, -1)) == 88);

    // pop y objetos con referencias
    KValue s = dc_string_new("x");
    assert(dc_array_push(a, s) && dc_refcount(s) == 2);
    KValue p = dc_array_pop(a);
    assert(kv_same(p, s) && dc_refcount(s) == 2);   // la referencia pasa al que llama
    dc_release(p);
    assert(dc_array_set(a, 0, s) && dc_refcount(s) == 2);
    assert(dc_array_set(a, 0, kv_int(1)) && dc_refcount(s) == 1);

    // congelado: no se escribe
    KValue f = dc_array_new(2);
    dc_array_push(f, s);
    dc_slot_add_flags(f, SLOT_FROZEN);
    assert(!dc_array_push(f, kv_int(1)) && kv_is_null(dc_array_pop(f)) && dc_array_len(f) == 1);

    // liberar el array suelta a sus hijos
    dc_release(a);
    dc_release(f);
    assert(dc_refcount(s) == 1);
    dc_release(s);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_array: OK");
    return 0;
}
