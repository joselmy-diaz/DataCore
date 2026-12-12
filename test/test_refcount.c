// Fase 4: contadores locales, destrucción de hijos e inmediatos/inmortales.
#include <assert.h>
#include <stdio.h>
#include "DataCore.h"
#include "arena.h"

// "Contenedor" de prueba con dos hijos
typedef struct { KValue a, b; int id; } Pair;
#define T_PAIR 30
#define T_LEAF 29
static int destroyed_pairs = 0, destroyed_leaves = 0;

static void pair_destroy(void* obj, KValue self) {
    Pair* p = obj;
    destroyed_pairs++;
    dc_release(p->a);
    dc_release(p->b);
}
static void leaf_destroy(void* obj, KValue self) { destroyed_leaves++; }

static KValue new_pair(KValue a, KValue b) {
    Pair* p;
    KValue v = arena_alloc(T_PAIR, (void**)&p);
    dc_retain(a); dc_retain(b);      // insertar en un contenedor hace retain
    p->a = a; p->b = b;
    return v;
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("rc");
    dc_heap_enter(h);
    assert(dc_type_register(T_PAIR, sizeof(Pair), pair_destroy, NULL, "pair"));
    assert(dc_type_register(T_LEAF, 8, leaf_destroy, NULL, "leaf"));

    // Un objeto que está en dos contenedores se libera una sola vez
    KValue leaf = arena_alloc(T_LEAF, NULL);
    assert(dc_refcount(leaf) == 1);
    KValue c1 = new_pair(leaf, KV_NULL);
    KValue c2 = new_pair(leaf, kv_int(5));
    assert(dc_refcount(leaf) == 3);
    dc_release(leaf);                         // soltamos la nuestra
    assert(dc_refcount(leaf) == 2 && destroyed_leaves == 0);
    dc_release(c1);
    assert(destroyed_pairs == 1 && destroyed_leaves == 0 && dc_refcount(leaf) == 1);
    dc_release(c2);
    assert(destroyed_pairs == 2 && destroyed_leaves == 1);
    assert(arena_get(leaf) == NULL && arena_get(c1) == NULL);

    // Liberar un contenedor suelta a sus hijos (anidado y profundo: sin recursión)
    KValue chain = arena_alloc(T_LEAF, NULL);
    destroyed_pairs = destroyed_leaves = 0;
    for (int i = 0; i < 200000; i++) {
        KValue next = new_pair(chain, KV_NULL);
        dc_release(chain);
        chain = next;
    }
    dc_release(chain);
    assert(destroyed_pairs == 200000 && destroyed_leaves == 1);
    assert(dc_heap_live(h) == 0);

    // Los inmediatos ignoran retain/release
    dc_retain(kv_int(3)); dc_release(kv_int(3));
    dc_release(KV_NULL); dc_release(KV_TRUE); dc_release(kv_double(1.5));

    // Los inmortales ignoran release
    KValue imm = arena_alloc(T_LEAF, NULL);
    dc_make_immortal(imm);
    destroyed_leaves = 0;
    for (int i = 0; i < 10; i++) dc_release(imm);
    assert(destroyed_leaves == 0 && arena_get(imm) != NULL);

    // Compartido: retain/release atómicos
    KValue s = arena_alloc_shared(T_LEAF, NULL);
    dc_retain(s);
    assert(dc_refcount(s) == 2);
    dc_release(s); dc_release(s);
    assert(destroyed_leaves == 1 && arena_get(s) == NULL);
    // try_retain sobre un objeto muerto falla
    assert(!dc_try_retain(s));

    printf("vivos al final: %zu (el inmortal)\n", dc_heap_live(h));
    dc_shutdown();
    puts("test_refcount: OK");
    return 0;
}
