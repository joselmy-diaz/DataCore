// Fase 10: serializador.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DataCore.h"

static KValue roundtrip(KValue v) {
    KValue b = dc_buffer_new(16);
    DcBuffer* p = dc_buffer_ptr(b);
    assert(dc_serialize(p, v));
    KValue out;
    assert(dc_deserialize_any(p, &out));
    assert(p->tail == p->head);   // lo consumió todo
    dc_release(b);
    return out;
}

static bool deep_eq(KValue a, KValue b);
typedef struct { KValue other; bool ok; } EqCtx;
static bool eq_cb(const char* k, KValue v, void* ud) {
    EqCtx* c = ud;
    if (!dc_dict_has(c->other, k) || !deep_eq(v, dc_dict_get(c->other, k))) c->ok = false;
    return c->ok;
}
static bool deep_eq(KValue a, KValue b) {
    if (kv_type(a) != kv_type(b)) {
        // una tabla se puede leer como tabla aunque fuera SharedMap
        if (!(dc_is_dict(a) && dc_is_dict(b))) return false;
    }
    if (dc_is_array(a)) {
        if (dc_array_len(a) != dc_array_len(b)) return false;
        for (uint32_t i = 0; i < dc_array_len(a); i++)
            if (!deep_eq(dc_array_get(a, i), dc_array_get(b, i))) return false;
        return true;
    }
    if (dc_is_dict(a)) {
        if (dc_dict_count(a) != dc_dict_count(b)) return false;
        EqCtx c = { b, true };
        dc_dict_foreach(a, eq_cb, &c);
        return c.ok;
    }
    if (kv_type(a) == TYPE_ENTRY)
        return strcmp(dc_entry_key(a), dc_entry_key(b)) == 0 && deep_eq(dc_entry_value(a), dc_entry_value(b));
    if (kv_is_double(a) && isnan(kv_to_number(a))) return isnan(kv_to_number(b));
    if (kv_type(a) == TYPE_TIME) return dc_time_seconds(a) == dc_time_seconds(b);
    if (dc_is_buffer(a)) return dc_buffer_len(a) == dc_buffer_len(b) &&
        memcmp(dc_buffer_ptr(a)->buffer, dc_buffer_ptr(b)->buffer, dc_buffer_len(a)) == 0;
    return kv_eq(a, b);
}

static void check(KValue v) {
    KValue r = roundtrip(v);
    assert(deep_eq(v, r));
    dc_release(r);
}

static KValue build_nested(void) {
    KValue root = dc_tree_new();
    KValue arr = dc_array_new(4);
    for (int i = 0; i < 5; i++) dc_array_push(arr, kv_int(i * i));
    KValue inner = dc_table_new(4);
    dc_dict_put(inner, "pi", kv_double(3.14159));
    dc_dict_put(inner, "ok", KV_TRUE);
    dc_dict_put(inner, "nada", KV_NULL);
    dc_array_push(arr, inner);
    dc_dict_put(root, "lista", arr);
    KValue s = dc_string_new("hola");
    dc_dict_put(root, "saludo", s);
    dc_dict_put(root, "neg", kv_int(-123456789));
    dc_release(arr); dc_release(inner); dc_release(s);
    return root;
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("ser");
    dc_heap_enter(h);

    // Inmediatos y números en todo el rango
    KValue imm[] = { KV_NULL, KV_TRUE, KV_FALSE, kv_int(0), kv_int(-1), kv_int(127), kv_int(128),
                     kv_int(-64), kv_int(1 << 20), kv_double(0.0), kv_double(-0.0), kv_double(1e300),
                     kv_double(INFINITY), kv_double(-INFINITY), kv_double(NAN), kv_double(-2.5) };
    for (size_t i = 0; i < sizeof imm / sizeof *imm; i++) check(imm[i]);
    int64_t edge[] = { INT64_MAX, INT64_MIN, (INT64_C(1) << 47), -(INT64_C(1) << 47) - 1, (INT64_C(1) << 32) + 5 };
    for (size_t i = 0; i < 5; i++) { KValue v = kv_int(edge[i]); check(v); dc_release(v); }

    // Cada tipo
    KValue s = dc_string_new("texto con ñ y \t tab");
    check(s);
    KValue e = dc_entry_new("clave", s);
    check(e);
    KValue t = dc_time_new();
    check(t);
    KValue buf = dc_buffer_new(4);
    dc_buffer_write(buf, "\x00\x01\x02\xff", 4);
    check(buf);
    KValue empty_arr = dc_array_new(0), empty_tab = dc_table_new(0), empty_tree = dc_tree_new();
    check(empty_arr); check(empty_tab); check(empty_tree);

    // Strings de 70 000 bytes y claves de 300 bytes
    char* big = malloc(70001);
    for (int i = 0; i < 70000; i++) big[i] = (char)('a' + i % 26);
    big[70000] = 0;
    KValue bs = dc_string_new(big);
    check(bs);
    char key[301];
    memset(key, 'k', 300); key[300] = 0;
    KValue kd = dc_table_new(4);
    dc_dict_put(kd, key, bs);
    check(kd);

    // Estructuras anidadas
    KValue nested = build_nested();
    check(nested);
    // Un SharedMap se escribe como tabla
    KValue sm = dc_smap_new();
    dc_smap_put(sm, "a", kv_int(1));
    KValue smr = roundtrip(sm);
    assert(dc_is_table(smr) && kv_to_int64(dc_dict_get(smr, "a")) == 1);
    dc_release(smr);
    // Lo no serializable falla limpio
    KValue ch = dc_channel_new(1);
    KValue tmp = dc_buffer_new(8);
    assert(!dc_serialize(dc_buffer_ptr(tmp), ch));
    dc_release(tmp);

    // Un buffer truncado en cada posición da error sin colgarse
    KValue full = dc_buffer_new(64);
    assert(dc_serialize(dc_buffer_ptr(full), nested));
    DcBuffer* fp = dc_buffer_ptr(full);
    size_t total = fp->head;
    for (size_t cut = 0; cut < total; cut++) {
        KValue part = dc_buffer_new(cut + 1);
        dc_buffer_write(part, fp->buffer, cut);
        KValue out;
        assert(!dc_deserialize_any(dc_buffer_ptr(part), &out));
        dc_release(part);
    }
    // Varint infinito y longitudes imposibles
    KValue bad = dc_buffer_new(16);
    uint8_t evil[] = { TYPE_NUM, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    dc_buffer_write(bad, evil, sizeof evil);
    KValue out;
    assert(!dc_deserialize_any(dc_buffer_ptr(bad), &out));
    dc_buffer_clear(bad);
    uint8_t huge[] = { TYPE_STRING, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, 'a' };
    dc_buffer_write(bad, huge, sizeof huge);
    assert(!dc_deserialize_any(dc_buffer_ptr(bad), &out));
    dc_buffer_clear(bad);
    // anidamiento demasiado profundo
    for (int i = 0; i < 1000; i++) { uint8_t a[2] = { TYPE_ARRAY, 1 }; dc_buffer_write(bad, a, 2); }
    uint8_t nul = TYPE_NULL;
    dc_buffer_write(bad, &nul, 1);
    assert(!dc_deserialize_any(dc_buffer_ptr(bad), &out));

    // Formato de referencia: los bytes exactos de una estructura conocida
    KValue ref = dc_tree_new();
    dc_dict_put(ref, "n", kv_int(-3));
    KValue hi = dc_string_new("hi");
    dc_dict_put(ref, "s", hi);
    dc_release(hi);
    KValue refb = dc_buffer_new(8);
    assert(dc_serialize(dc_buffer_ptr(refb), ref));
    const uint8_t expected[] = { 0x09, 0x02,                   // árbol con 2 pares
                                 0x01, 'n', 0x03, 0x05,        // "n" -> NUM zigzag(-3)=5
                                 0x01, 's', 0x07, 0x02, 'h', 'i' };
    DcBuffer* rp = dc_buffer_ptr(refb);
    assert(rp->head == sizeof expected && memcmp(rp->buffer, expected, sizeof expected) == 0);

    dc_release(s); dc_release(e); dc_release(t); dc_release(buf);
    dc_release(empty_arr); dc_release(empty_tab); dc_release(empty_tree);
    dc_release(bs); dc_release(kd); dc_release(nested); dc_release(sm); dc_release(ch);
    dc_release(full); dc_release(bad); dc_release(ref); dc_release(refb);
    free(big);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_serializer: OK");
    return 0;
}
