// Fase 4: un hilo reutiliza el mismo índice en bucle mientras otro valida un
// handle viejo; el handle viejo nunca se acepta dentro de la ventana de la
// generación. Además se mide cuántas reutilizaciones aguanta la generación.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include "DataCore.h"
#include "arena.h"

#define T_OBJ 30
static KValue stale;
static _Atomic int stop = 0;
static _Atomic long accepted = 0, checks = 0;

static void* validator(void* arg) {
    while (!atomic_load(&stop)) {
        KValue h;
        __atomic_load(&stale, &h, __ATOMIC_SEQ_CST);
        bool got_ptr = arena_get(h) != NULL;
        bool got_ref = dc_try_retain(h);
        if (got_ref) dc_release(h);
        // Solo cuenta si `h` sigue siendo el handle viejo de la ronda actual:
        // si el hilo se durmió y pasó de ronda, la generación pudo dar la
        // vuelta (más de 2047 reusos) y aceptarlo sería lo esperado.
        KValue now;
        __atomic_load(&stale, &now, __ATOMIC_SEQ_CST);
        if (!kv_same(now, h)) continue;
        if (got_ptr) atomic_fetch_add(&accepted, 1);
        if (got_ref) atomic_fetch_add(&accepted, 1);
        atomic_fetch_add(&checks, 1);
    }
    return NULL;
}

int main(void) {
    dc_init();
    assert(dc_type_register(T_OBJ, 16, NULL, NULL, "obj"));

    // 1) Medir: cuántas reutilizaciones hasta que la generación se repite
    KValue first = arena_alloc_shared(T_OBJ, NULL);
    uint32_t idx = kv_handle_index(first);
    arena_free(first);
    int reuses = 0;
    for (;;) {
        KValue v = arena_alloc_shared(T_OBJ, NULL);
        assert(kv_handle_index(v) == idx);   // la lista global es LIFO
        reuses++;
        bool repeats = arena_get(first) != NULL;
        arena_free(v);
        if (repeats) break;
    }
    printf("La generación se repite tras %d reutilizaciones (KV_GEN_BITS=%u)\n", reuses, KV_GEN_BITS);
    assert(reuses == (int)KV_GEN_MASK + 1);

    // 2) Concurrente: handle viejo validado mientras el índice se reutiliza,
    //    sin llegar a dar la vuelta a la generación (menos de 2047 reusos por
    //    handle viejo).
    KValue v0 = arena_alloc_shared(T_OBJ, NULL);
    arena_free(v0);
    __atomic_store(&stale, &v0, __ATOMIC_SEQ_CST);
    pthread_t t;
    pthread_create(&t, NULL, validator, NULL);
    for (int round = 0; round < 50; round++) {
        KValue old;
        __atomic_load(&stale, &old, __ATOMIC_SEQ_CST);
        for (uint32_t i = 0; i < KV_GEN_MASK - 3; i++) {
            KValue v = arena_alloc_shared(T_OBJ, NULL);
            assert(kv_handle_index(v) == kv_handle_index(old));
            assert(kv_handle_gen(v) != kv_handle_gen(old));
            dc_release(v);
        }
        // Un handle viejo nuevo para la siguiente ronda
        KValue w = arena_alloc_shared(T_OBJ, NULL);
        arena_free(w);
        __atomic_store(&stale, &w, __ATOMIC_SEQ_CST);
    }
    atomic_store(&stop, 1);
    pthread_join(t, NULL);
    printf("Comprobaciones: %ld, handles viejos aceptados: %ld\n", atomic_load(&checks), atomic_load(&accepted));
    assert(atomic_load(&accepted) == 0);
    dc_shutdown();
    puts("test_mt_aba: OK");
    return 0;
}
