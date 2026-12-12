// Fase 4: un hilo suelta la última referencia mientras otros hacen
// try_retain. Cada intento obtiene el objeto vivo o falla; nunca lee un
// objeto destruido.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include "DataCore.h"
#include "arena.h"

#define T_OBJ 30
#define READERS 4
#define ROUNDS 20000
#define MAGIC 0x5EC12E7u

typedef struct { _Atomic uint32_t magic; } Obj_;
static _Atomic int destroyed = 0;
static void obj_destroy(void* o, KValue self) {
    Obj_* x = o;
    // Si alguien tuviera una referencia, vería este valor
    atomic_store(&x->magic, 0xDEADu);
    atomic_fetch_add(&destroyed, 1);
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static KValue current;                        // protegido por mu (solo el handle)
static _Atomic int stop = 0;
static _Atomic long ok_hits = 0, misses = 0;

static void* reader(void* arg) {
    while (!atomic_load(&stop)) {
        pthread_mutex_lock(&mu);
        KValue h = current;                   // copia del handle, sin referencia
        pthread_mutex_unlock(&mu);
        if (dc_try_retain(h)) {
            Obj_* o = arena_get(h);
            assert(o != NULL);
            assert(atomic_load(&o->magic) == MAGIC);   // nunca un objeto destruido
            atomic_fetch_add(&ok_hits, 1);
            dc_release(h);
        } else {
            atomic_fetch_add(&misses, 1);
        }
    }
    return NULL;
}

int main(void) {
    dc_init();
    size_t base_shared = dc_shared_live();   // constantes de dc_init
    assert(dc_type_register(T_OBJ, sizeof(Obj_), obj_destroy, NULL, "obj"));
    pthread_t t[READERS];
    pthread_mutex_lock(&mu);
    Obj_* o;
    current = arena_alloc_shared(T_OBJ, (void**)&o);
    atomic_store(&o->magic, MAGIC);
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < READERS; i++) pthread_create(&t[i], NULL, reader, NULL);
    for (int r = 0; r < ROUNDS; r++) {
        Obj_* n;
        KValue nv = arena_alloc_shared(T_OBJ, (void**)&n);
        atomic_store(&n->magic, MAGIC);
        pthread_mutex_lock(&mu);
        KValue old = current;
        current = nv;
        pthread_mutex_unlock(&mu);
        dc_release(old);                      // última referencia del dueño
    }
    atomic_store(&stop, 1);
    for (int i = 0; i < READERS; i++) pthread_join(t[i], NULL);
    dc_release(current);
    assert(atomic_load(&destroyed) == ROUNDS + 1);
    assert(dc_shared_live() == base_shared);
    printf("try_retain: %ld aciertos, %ld fallos limpios\n", atomic_load(&ok_hits), atomic_load(&misses));
    dc_shutdown();
    puts("test_mt_try_retain: OK");
    return 0;
}
