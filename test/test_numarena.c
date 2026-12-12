// Fase 5: arena de números.
#include <assert.h>
#include <stdio.h>
#include "DataCore.h"

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("num");
    dc_heap_enter(h);

    // Un millón de enteros grandes creados y liberados: la memoria vuelve al pool
    size_t used_before = 0;
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < 1000000; i++) {
            int64_t x = INT64_MAX - i;
            KValue v = kv_int(x);
            assert(kv_is_handle(v) && kv_to_int64(v) == x);
            dc_release(v);
        }
        assert(dc_heap_live(h) == 0);
        size_t used = atomic_load(&atomic_load(&dc_pools[TYPE_INT64])->next_index);
        if (round == 0) used_before = used;
        else assert(used == used_before);   // no crece: se reutilizan los slots
        assert(used < 1024);                 // nunca hubo más de unos pocos vivos
    }
    // Muchos vivos a la vez y luego liberados
    static KValue many[100000];
    for (int i = 0; i < 100000; i++) many[i] = kv_int((INT64_C(1) << 50) + i);
    for (int i = 0; i < 100000; i++) assert(kv_to_int64(many[i]) == (INT64_C(1) << 50) + i);
    for (int i = 0; i < 100000; i++) dc_release(many[i]);
    assert(dc_heap_live(h) == 0);

    // dc_num_share de un número da una copia congelada en el compartido
    KValue big = kv_int(INT64_MIN);
    KValue sh = dc_num_share(big);
    assert(!kv_same(sh, big));
    assert(kv_eq(sh, big));
    assert(dc_slot_flags(sh) & SLOT_SHARED);
    assert(dc_slot_flags(sh) & SLOT_FROZEN);
    KValue sh2 = dc_num_share(sh);      // compartir algo compartido: otra referencia
    assert(kv_same(sh2, sh) && dc_refcount(sh) == 2);
    dc_release(sh2); dc_release(sh); dc_release(big);
    assert(dc_shared_live() == 3);      // solo las tres constantes inmortales
    // Un inmediato se comparte tal cual
    assert(kv_same(dc_num_share(kv_int(5)), kv_int(5)));

    // Las constantes inmortales no se liberan
    KValue zero = dc_num_box_double(0.0), one = dc_num_box_double(1.0), m1 = dc_num_box_double(-1.0);
    assert(dc_slot_flags(zero) & SLOT_IMMORTAL);
    for (int i = 0; i < 100; i++) { dc_release(zero); dc_release(one); dc_release(m1); }
    assert(kv_to_number(zero) == 0.0 && kv_to_number(one) == 1.0 && kv_to_number(m1) == -1.0);
    assert(kv_is_double(one) && kv_eq(one, kv_double(1.0)));
    // -0.0 no usa la constante 0.0
    KValue nz = dc_num_box_double(-0.0);
    assert(!kv_same(nz, zero));
    dc_release(nz);
    // Una caja de double funciona como double
    KValue pi = dc_num_box_double(3.25);
    assert(kv_type(pi) == TYPE_NUMFL && kv_to_number(pi) == 3.25 && kv_eq(pi, kv_double(3.25)));
    dc_release(pi);

    assert(dc_heap_destroy(h) == 0);
    dc_shutdown();
    puts("test_numarena: OK");
    return 0;
}
