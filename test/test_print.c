// Fase 11: la salida impresa de cada tipo coincide con un texto esperado.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DataCore.h"

static void expect(KValue v, const char* want) {
    char* got = dc_to_cstring(v);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "esperado: [%s]\nobtenido: [%s]\n", want, got);
        assert(0);
    }
    free(got);
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("print");
    dc_heap_enter(h);

    expect(KV_NULL, "null");
    expect(KV_TRUE, "true");
    expect(KV_FALSE, "false");
    expect(kv_int(-42), "-42");
    KValue big = kv_int(INT64_MAX);
    expect(big, "9223372036854775807");
    dc_release(big);
    expect(kv_double(2.5), "2.5");
    KValue s = dc_string_new("hola");
    expect(s, "hola");

    KValue a = dc_array_new(3);
    dc_array_push(a, kv_int(1));
    dc_array_push(a, s);
    dc_array_push(a, KV_NULL);
    expect(a, "[1, hola, null]");

    KValue t = dc_tree_new();
    dc_dict_put(t, "b", kv_int(2));
    dc_dict_put(t, "a", a);
    expect(t, "{a: [1, hola, null], b: 2}");   // el árbol sale ordenado

    KValue tab = dc_table_new(8);
    dc_dict_put(tab, "x", KV_TRUE);
    expect(tab, "{x: true}");

    KValue e = dc_entry_new("k", kv_int(7));
    expect(e, "k: 7");

    KValue f = dc_function_new(NULL);
    expect(f, "<Function Object>");
    KValue b = dc_buffer_new(4);
    dc_buffer_write(b, "abc", 3);
    expect(b, "<Buffer 3 bytes>");

    // handle liberado
    KValue dead = dc_string_new("x");
    dc_release(dead);
    char* got = dc_to_cstring(dead);
    assert(strncmp(got, "<handle liberado", 16) == 0);
    free(got);

    // printObjf sin salto de línea; printObj con salto
    char* buf = NULL; size_t len = 0;
    FILE* mem = open_memstream(&buf, &len);
    dc_fprint(mem, kv_int(1));
    dc_fprintln(mem, kv_int(2));
    fclose(mem);
    assert(strcmp(buf, "12\n") == 0);   // sin colores: no es una terminal
    free(buf);

    // Colores forzados
    dc_print_set_colors(1);
    buf = NULL; mem = open_memstream(&buf, &len);
    dc_fprint(mem, KV_TRUE);
    fclose(mem);
    assert(strstr(buf, "\x1b[") != NULL);
    free(buf);
    dc_print_set_colors(-1);

    dc_release(s); dc_release(a); dc_release(t); dc_release(tab); dc_release(e);
    dc_release(f); dc_release(b);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_print: OK");
    return 0;
}
