// Detalles propios del modo KV64 (fase 2): NaN normalizados y handles que
// conservan cada campo en su valor máximo.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "DataCore.h"

static uint64_t raw(KValue v) { uint64_t u; memcpy(&u, &v, sizeof u); return u; }

int main(void) {
    assert(sizeof(KValue) == 8);

    // Cualquier NaN (signo y carga) sale normalizado al NaN positivo canónico
    uint64_t nans[] = { 0x7FF8000000000000ull, 0xFFF8000000000000ull, 0x7FF0000000000001ull,
                        0xFFFFFFFFFFFFFFFFull, 0xFFFB000000000123ull, 0x7FFFFFFFFFFFFFFFull };
    for (size_t i = 0; i < sizeof nans / sizeof *nans; i++) {
        double d; memcpy(&d, &nans[i], 8);
        KValue v = kv_double(d);
        assert(raw(v) == 0x7FF8000000000000ull);
        assert(kv_is_double(v) && !kv_is_handle(v) && !kv_is_null(v) && !kv__is_imm_int(v));
    }

    // Bordes de los enteros inmediatos (48 bits)
    assert(kv__imm_int_fits(KV_INT_MAX) && kv__imm_int_fits(KV_INT_MIN));
    assert(!kv__imm_int_fits(KV_INT_MAX + 1) && !kv__imm_int_fits(KV_INT_MIN - 1));
    assert(kv__imm_int_get(kv__make_imm_int(KV_INT_MAX)) == KV_INT_MAX);
    assert(kv__imm_int_get(kv__make_imm_int(KV_INT_MIN)) == KV_INT_MIN);
    assert(kv__imm_int_get(kv__make_imm_int(-1)) == -1);

    // Handles: cada campo al máximo y combinaciones
    KValue h = kv_make_handle(255, true, KV_GEN_MASK, KV_MAX_INDEX);
    assert(kv_is_handle(h) && !kv_is_double(h) && !kv__is_imm_int(h));
    assert(kv_handle_type(h) == 255 && kv_handle_shared(h));
    assert(kv_handle_gen(h) == KV_GEN_MASK && kv_handle_index(h) == KV_MAX_INDEX);
    KValue h2 = kv_make_handle(7, false, 0, 1);
    assert(kv_handle_type(h2) == 7 && !kv_handle_shared(h2) && kv_handle_gen(h2) == 0 && kv_handle_index(h2) == 1);
    KValue h3 = kv_make_handle(0, false, KV_GEN_MASK, 0);
    assert(kv_handle_type(h3) == 0 && kv_handle_gen(h3) == KV_GEN_MASK && kv_handle_index(h3) == 0);
    // un campo no pisa a los otros
    KValue h4 = kv_make_handle(1, false, 0, KV_MAX_INDEX);
    assert(kv_handle_type(h4) == 1 && kv_handle_gen(h4) == 0 && !kv_handle_shared(h4));
    assert(KV_MAX_INDEX == (1u << 28) - 1 && KV_GEN_MASK == 2047);

    // Ningún etiquetado es un double
    assert(!kv_is_double(KV_NULL) && !kv_is_double(KV_TRUE) && !kv_is_double(kv_int(5)));
    // -inf sí es double
    assert(kv_is_double(kv_double(-INFINITY)));

    puts("test_kvalue_kv64: OK");
    return 0;
}
