// Fase 3: arena, heaps y registro de tipos.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "DataCore.h"
#include "arena.h"

typedef struct { int64_t a, b; char name[16]; } Thing;

#define T_THING 30
#define T_TINY  29
#define T_BIG   28

int main(void) {
    dc_init();
    KHeap* heap = dc_heap_create("test");
    dc_heap_enter(heap);

    assert(dc_type_register(T_THING, sizeof(Thing), NULL, NULL, "thing"));
    assert(!dc_type_register(T_THING, sizeof(Thing), NULL, NULL, "thing")); // ya existe
    assert(dc_type_is_registered(T_THING));
    assert(strcmp(dc_type_name(T_THING), "thing") == 0);
    assert(dc_type_find("thing") == T_THING);

    // Un tipo no registrado se rechaza
    void* ptr = (void*)1;
    KValue bad = arena_alloc(27, &ptr);
    assert(kv_is_null(bad) && ptr == NULL);
    assert(arena_get(kv_make_handle(27, false, 0, 1)) == NULL);

    // Asignar: objeto a ceros salvo el byte de tipo (cabecera del puente), handle con el tipo
    Thing* t = NULL;
    KValue v = arena_alloc(T_THING, (void**)&t);
    assert(kv_is_handle(v) && kv_handle_type(v) == T_THING && !kv_handle_shared(v));
    assert(t && *(uint8_t*)t == T_THING && (t->a & ~(int64_t)0xFF) == 0 && t->b == 0);
    assert(arena_get(v) == t);
    assert(kv_type(v) == T_THING);
    t->a = 7;
    assert(dc_slot_flags(v) & SLOT_LIVE);
    assert(dc_heap_live(heap) == 1);

    // Liberar: el handle viejo devuelve NULL; el slot se reutiliza con otra generación
    uint32_t idx = kv_handle_index(v), gen = kv_handle_gen(v);
    arena_free(v);
    assert(arena_get(v) == NULL);
    assert(dc_heap_live(heap) == 0);
    Thing* t2;
    KValue v2 = arena_alloc(T_THING, (void**)&t2);
    assert(kv_handle_index(v2) == idx);              // la caché del heap es LIFO
    assert(kv_handle_gen(v2) == ((gen + 1) & KV_GEN_MASK));
    assert(t2->a == T_THING);                              // limpio
    assert(arena_get(v) == NULL && arena_get(v2) == t2);
    arena_free(v2);

    // Índice 0 y fuera de rango no son válidos
    assert(arena_get(kv_make_handle(T_THING, false, 0, 0)) == NULL);
    assert(arena_get(kv_make_handle(T_THING, false, 0, KV_MAX_INDEX)) == NULL);
    // Un handle "compartido" de un objeto local no valida
    KValue v3 = arena_alloc(T_THING, NULL);
    assert(arena_get(kv_make_handle(T_THING, true, kv_handle_gen(v3), kv_handle_index(v3))) == NULL);
    arena_free(v3);

    // Los punteros siguen estables cuando el pool crece
    enum { N = 20000 };
    static KValue vs[N];
    static Thing* ps[N];
    for (int i = 0; i < N; i++) {
        vs[i] = arena_alloc(T_THING, (void**)&ps[i]);
        ps[i]->a = i; ps[i]->b = -i;
    }
    for (int i = 0; i < N; i++) {
        assert(arena_get(vs[i]) == ps[i]);
        assert(ps[i]->a == i && ps[i]->b == -i);
    }
    for (int i = 0; i < N; i++) arena_free(vs[i]);
    assert(dc_heap_live(heap) == 0);

    // El límite de índices: un pool de prueba de slots pequeños con un tope bajo.
    // (El tope real en KV64 es 2^28 - 1; aquí se comprueba que agotar el pool
    //  falla de forma limpia y que liberar devuelve espacio.)
    assert(dc_type_register_ex(T_TINY, 1, NULL, NULL, "tiny", 1000));
    static KValue tiny[1001];
    int got = 0;
    for (int i = 0; i < 1001; i++) {
        tiny[i] = arena_alloc(T_TINY, NULL);
        if (kv_is_null(tiny[i])) break;
        got++;
    }
    assert(got == 1000);
    assert(kv_is_null(arena_alloc(T_TINY, NULL)));
    arena_free(tiny[500]);
    KValue again = arena_alloc(T_TINY, NULL);
    assert(!kv_is_null(again) && kv_handle_index(again) == kv_handle_index(tiny[500]));
    tiny[500] = again;
    for (int i = 0; i < got; i++) arena_free(tiny[i]);
    // El tope nunca pasa de KV_MAX_INDEX
    assert(dc_type_register_ex(T_BIG, 1, NULL, NULL, "big", 0xFFFFFFFFu));
    assert(atomic_load(&dc_pools[T_BIG])->max_index <= KV_MAX_INDEX);

    // Objetos grandes: chunks más pequeños, pero funcionan igual
    int tb = dc_type_alloc(64 * 1024, NULL, NULL, "huge");
    assert(tb >= DC_TYPE_PLUGIN_FIRST);
    uint8_t* hp;
    KValue hv = arena_alloc((uint8_t)tb, (void**)&hp);
    memset(hp, 0xAB, 64 * 1024);
    assert(arena_get(hv) == hp);
    arena_free(hv);

    // Compartido
    Thing* st;
    size_t base_shared = dc_shared_live();   // constantes inmortales de dc_init
    KValue sv = arena_alloc_shared(T_THING, (void**)&st);
    assert(kv_handle_shared(sv) && (dc_slot_flags(sv) & SLOT_SHARED));
    assert(arena_get(sv) == st);
    assert(dc_shared_live() == base_shared + 1);
    arena_free(sv);
    assert(arena_get(sv) == NULL && dc_shared_live() == base_shared);

    // Agotar el rango de tipos de plugins falla de forma limpia
    int count = 1;   // "huge" ya ocupa uno
    while (dc_type_alloc(8, NULL, NULL, "plugin") >= 0) count++;
    assert(count == DC_TYPE_PLUGIN_LAST - DC_TYPE_PLUGIN_FIRST + 1);
    assert(dc_type_alloc(8, NULL, NULL, "otro") == -1);

    arena_dump(stdout);
    dc_debug_print(stdout, v2);
    assert(dc_heap_destroy(heap) == 0);
    dc_shutdown();
    puts("test_arena: OK");
    return 0;
}
