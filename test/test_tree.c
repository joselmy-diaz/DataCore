// Fase 6: árbol AVL.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "DataCore.h"

typedef struct { char last[64]; int n; bool ordered; } Walk;
static bool walk_cb(const char* key, KValue v, void* ud) {
    Walk* w = ud;
    if (w->n > 0 && strcmp(w->last, key) >= 0) w->ordered = false;
    snprintf(w->last, sizeof w->last, "%s", key);
    w->n++;
    return true;
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("tree");
    dc_heap_enter(h);
    KValue t = dc_tree_new();
    assert(dc_is_tree(t) && dc_is_dict(t));

    // Claves distintas con el mismo hash (djb2: "Aa" y "BB" colisionan) y
    // claves cuyo hash FNV choca en los bits bajos: el árbol compara claves.
    assert(dc_tree_insert(t, dc_entry_new("Aa", kv_int(1))));
    assert(dc_tree_insert(t, dc_entry_new("BB", kv_int(2))));
    assert(dc_tree_size(t) == 2);
    assert(kv_to_int64(dc_tree_get(t, "Aa")) == 1 && kv_to_int64(dc_tree_get(t, "BB")) == 2);

    // Reemplazar no cambia size
    assert(dc_tree_insert(t, dc_entry_new("Aa", kv_int(10))));
    assert(dc_tree_size(t) == 2 && kv_to_int64(dc_tree_get(t, "Aa")) == 10);

    // Muchas claves: altura ≤ 1,44·log2(n) y recorrido ordenado
    char key[32];
    int n = 50000;
    for (int i = 0; i < n; i++) {
        snprintf(key, sizeof key, "%08d", (i * 7919) % n);   // orden mezclado
        assert(dc_dict_put(t, key, kv_int(i)));
    }
    for (int i = 0; i < n; i++) {   // y en orden creciente, el peor caso sin balanceo
        snprintf(key, sizeof key, "s%08d", i);
        assert(dc_dict_put(t, key, kv_int(i)));
    }
    uint32_t size = dc_tree_size(t);
    assert(size == (uint32_t)(2 * n + 2));
    int height = dc_tree_height(t);
    printf("n=%u altura=%d límite=%.1f\n", size, height, 1.44 * log2((double)size) + 1);
    assert(height <= 1.44 * log2((double)size + 2) - 0.328 + 1);
    Walk w = { "", 0, true };
    dc_tree_foreach(t, walk_cb, &w);
    assert(w.ordered && w.n == (int)size);
    assert(dc_dict_has(t, "s00000042") && !dc_dict_has(t, "zzz"));

    dc_release(t);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_tree: OK");
    return 0;
}
