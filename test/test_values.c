// Fase 5: strings, entradas, tiempo y funciones.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DataCore.h"

static KValue my_fun(struct KContext* ctx, KValue args, KValue self) { return kv_int(99); }

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("values");
    dc_heap_enter(h);

    // Strings que crecen y encogen
    KValue s = dc_string_new("hola");
    assert(dc_is_string(s) && kv_type(s) == TYPE_STRING);
    assert(strcmp(dc_string_chars(s), "hola") == 0 && dc_string_len(s) == 4);
    char big[5000];
    memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = 0;
    assert(dc_string_set(s, big));
    assert(dc_string_len(s) == sizeof big - 1 && dc_string_chars(s)[100] == 'x');
    assert(dc_string_set(s, "ab"));
    assert(strcmp(dc_string_chars(s), "ab") == 0 && dc_string_len(s) == 2);
    for (int i = 0; i < 1000; i++) assert(dc_string_append(s, "0123456789", 10));
    assert(dc_string_len(s) == 2 + 10000);
    assert(dc_string_set(s, dc_string_chars(s) + 5));   // se solapa con sí mismo
    assert(dc_string_len(s) == 10000 - 3);
    KValue e = dc_string_new(NULL);
    assert(dc_string_len(e) == 0 && strcmp(dc_string_chars(e), "") == 0);
    KValue ab = dc_string_new("ab"), cd = dc_string_new("cd");
    KValue c = dc_string_concat(ab, cd);
    dc_release(ab); dc_release(cd);
    assert(strcmp(dc_string_chars(c), "abcd") == 0);
    // kv_eq/kv_hash por contenido
    KValue c2 = dc_string_new("abcd");
    assert(kv_eq(c, c2) && kv_hash(c) == kv_hash(c2) && !kv_same(c, c2));
    KValue abce = dc_string_new("abce");
    assert(!kv_eq(c, abce));
    dc_release(abce);

    // getString sobre valores que no son strings
    assert(strcmp(dc_string_chars(kv_int(5)), "") == 0);
    assert(strcmp(dc_string_chars(KV_NULL), "") == 0);
    assert(dc_string_len(kv_double(1.0)) == 0);
    assert(!dc_string_set(kv_int(5), "x"));

    // Un string congelado no se puede cambiar
    KValue fz = dc_string_new("fijo");
    dc_slot_add_flags(fz, SLOT_FROZEN);
    assert(!dc_string_set(fz, "otro") && strcmp(dc_string_chars(fz), "fijo") == 0);
    assert(!dc_string_append(fz, "x", 1));

    // Entradas con claves largas; retain del valor
    char key[1000];
    memset(key, 'k', sizeof key - 1); key[sizeof key - 1] = 0;
    KValue val = dc_string_new("valor");
    KValue en = dc_entry_new(key, val);
    assert(dc_refcount(val) == 2);
    assert(strcmp(dc_entry_key(en), key) == 0);
    assert(kv_same(dc_entry_value(en), val));
    dc_entry_set_value(en, kv_int(3));
    assert(dc_refcount(val) == 1 && kv_to_int64(dc_entry_value(en)) == 3);
    dc_entry_set_value(en, val);
    dc_release(en);
    assert(dc_refcount(val) == 1);
    dc_release(val);

    // setTimeFuture con nanosegundos que pasan de un segundo
    KValue t = dc_time_new();
    struct timespec before, ts;
    clock_gettime(CLOCK_REALTIME, &before);
    dc_time_set_future(t, 1, 2500000000LL);   // +1 s + 2.5 s
    assert(dc_time_get(t, &ts));
    assert(ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000L);
    double diff = (ts.tv_sec - before.tv_sec) + (ts.tv_nsec - before.tv_nsec) / 1e9;
    assert(diff > 3.4 && diff < 3.7);
    dc_time_set_future(t, 0, -1500000000LL);  // negativos también se normalizan
    assert(dc_time_get(t, &ts) && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000L);
    assert(dc_time_seconds(t) > 0);
    dc_release(t);

    // Funciones
    KValue f = dc_function_new(my_fun);
    assert(kv_type(f) == TYPE_FUNCTION);
    DcFun fn = dc_function_get(f);
    assert(fn && kv_to_int64(fn(NULL, KV_NULL, KV_NULL)) == 99);
    dc_release(f);
    const char* names[] = { "a", "b" };
    KValue uf = dc_user_function_new(123, 2, names);
    DcUserFunction* ufp = arena_get(uf);
    assert(ufp->bytecode_offset == 123 && ufp->param_count == 2 && strcmp(ufp->param_names[1], "b") == 0);
    dc_release(uf);

    assert(strcmp(dc_kind_name(kv_int(1)), "number") == 0);
    assert(strcmp(dc_kind_name(s), "string") == 0);

    // Limpieza: lo que queda vivo se libera para que ASan no vea fugas
    dc_release(s); dc_release(e); dc_release(c); dc_release(c2); dc_release(fz);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_values: OK");
    return 0;
}
