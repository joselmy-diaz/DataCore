// Fase 7: dc_share, dc_freeze y objetos congelados.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "DataCore.h"

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("share");
    dc_heap_enter(h);
    size_t base_shared = dc_shared_live();

    // Inmediatos: igual
    assert(kv_same(dc_share(kv_int(4)), kv_int(4)));
    assert(kv_same(dc_share(KV_TRUE), KV_TRUE));

    // Grafo con aliasing: dos referencias al mismo objeto siguen siendo uno
    KValue str = dc_string_new("compartido");
    KValue inner = dc_array_new(2);
    dc_array_push(inner, kv_int(1));
    KValue arr = dc_array_new(4);
    dc_array_push(arr, str);
    dc_array_push(arr, str);
    dc_array_push(arr, inner);
    KValue dict = dc_table_new(8);
    dc_dict_put(dict, "lista", arr);
    dc_dict_put(dict, "texto", str);
    dc_dict_put(dict, "otra", inner);
    KValue tree = dc_tree_new();
    dc_dict_put(tree, "d", dict);
    KValue big = kv_int(INT64_MAX);              // entero en la arena (nuestra referencia)
    dc_dict_put(tree, "n", big);
    dc_release(big);

    KValue s = dc_share(tree);
    assert(dc_is_shared(s) && dc_is_frozen(s) && !kv_same(s, tree));
    KValue sd = dc_dict_get(s, "d");
    assert(dc_is_shared(sd) && dc_is_frozen(sd));
    KValue sarr = dc_dict_get(sd, "lista");
    assert(dc_array_len(sarr) == 3);
    KValue s0 = dc_array_get(sarr, 0), s1 = dc_array_get(sarr, 1);
    assert(kv_same(s0, s1));                                 // aliasing respetado
    assert(kv_same(s0, dc_dict_get(sd, "texto")));
    assert(kv_same(dc_array_get(sarr, 2), dc_dict_get(sd, "otra")));
    assert(strcmp(dc_string_chars(s0), "compartido") == 0 && dc_is_shared(s0));
    assert(kv_to_int64(dc_dict_get(s, "n")) == INT64_MAX && dc_is_shared(dc_dict_get(s, "n")));
    // compartir algo compartido es otra referencia
    KValue s_again = dc_share(s);
    assert(kv_same(s_again, s) && dc_refcount(s) == 2);
    dc_release(s_again);

    // Escribir en un objeto congelado falla
    assert(!dc_array_push(sarr, kv_int(9)) && dc_array_len(sarr) == 3);
    assert(!dc_dict_put(sd, "x", kv_int(1)) && !dc_dict_has(sd, "x"));
    assert(!dc_string_set(s0, "otro"));
    assert(!dc_tree_insert(s, dc_entry_new("z", kv_int(1))));

    // Ciclo: un array que se contiene a sí mismo
    KValue cyc = dc_array_new(1);
    dc_array_push(cyc, cyc);
    KValue scyc = dc_share(cyc);
    assert(kv_same(dc_array_get(scyc, 0), scyc));
    // (un ciclo no lo libera el contador: se rompe a mano para el test)
    DcArray* cp = arena_get(scyc);
    KValue self = cp->items[0];
    cp->length = 0;
    dc_release(self);
    dc_release(scyc);
    DcArray* lp = arena_get(cyc);
    lp->length = 0;
    dc_release(cyc);   // la referencia del propio array
    dc_release(cyc);   // la nuestra

    // dc_freeze mueve una hoja con lrefs == 1 sin copiar
    KValue leaf = dc_string_new("mover");
    DcString* before = arena_get(leaf);
    KValue moved = dc_freeze(leaf);
    assert(dc_is_shared(moved) && dc_is_frozen(moved));
    assert(arena_get(moved) == before);             // el mismo slot
    assert(arena_get(leaf) == NULL);                // el handle local ya no vale
    dc_release(moved);
    // con más referencias, copia
    KValue l2 = dc_string_new("copiar");
    dc_retain(l2);
    KValue f2 = dc_freeze(l2);
    assert(dc_is_shared(f2) && !kv_same(f2, l2) && dc_refcount(l2) == 1);
    dc_release(f2); dc_release(l2);

    // Un contenedor compartido nunca guarda un valor local
    KValue m = dc_smap_new();
    KValue local = dc_string_new("local");
    assert(dc_smap_put(m, "k", local));
    KValue got = dc_smap_get(m, "k");
    assert(!kv_same(got, local) && dc_is_shared(got) && kv_eq(got, local));
    dc_release(got);
    KValue sa = dc_sarray_new();
    assert(dc_sarray_push(sa, local));
    KValue g2 = dc_sarray_get(sa, 0);
    assert(dc_is_shared(g2) && !kv_same(g2, local));
    dc_release(g2);
    dc_release(local);
    // root es un SharedMap inmortal
    KValue r = dc_root();
    assert(dc_is_smap(r) && kv_same(r, dc_root()));
    uint64_t v0 = dc_smap_version(r);
    dc_smap_put(r, "modulo", kv_int(1));
    assert(dc_smap_version(r) == v0 + 1);
    assert(dc_dict_has(r, "modulo"));

    dc_release(m); dc_release(sa);
    dc_release(s);
    dc_release(tree); dc_release(dict); dc_release(arr); dc_release(inner); dc_release(str);
    assert(dc_heap_live(h) == 0);
    printf("compartidos vivos: %zu (base %zu + root)\n", dc_shared_live(), base_shared);
    assert(dc_shared_live() == base_shared + 1);   // root
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_share: OK");
    return 0;
}
