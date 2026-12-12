// Fase 4: 8 hilos hacen un millón de retain/release sobre el mismo objeto
// compartido; el objeto se destruye exactamente una vez.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include "DataCore.h"
#include "arena.h"

#define T_OBJ 30
#define THREADS 8
#define ITERS 1000000

static _Atomic int destroyed = 0;
static void obj_destroy(void* obj, KValue self) { atomic_fetch_add(&destroyed, 1); }
static KValue shared_obj;

static void* worker(void* arg) {
    for (int i = 0; i < ITERS; i++) {
        dc_retain(shared_obj);
        dc_release(shared_obj);
    }
    dc_release(shared_obj);   // la referencia que le dio main
    return NULL;
}

int main(void) {
    dc_init();
    size_t base_shared = dc_shared_live();   // constantes de dc_init
    assert(dc_type_register(T_OBJ, 16, obj_destroy, NULL, "obj"));
    shared_obj = arena_alloc_shared(T_OBJ, NULL);
    for (int i = 0; i < THREADS; i++) dc_retain(shared_obj);
    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, worker, NULL);
    dc_release(shared_obj);   // main suelta la suya mientras los hilos trabajan
    for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
    assert(atomic_load(&destroyed) == 1);
    assert(arena_get(shared_obj) == NULL);
    assert(dc_shared_live() == base_shared);
    dc_shutdown();
    puts("test_mt_refcount: OK");
    return 0;
}
