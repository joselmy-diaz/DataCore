// Suite de conformidad de kvalue.h: solo usa la API pública, así que tiene
// que pasar igual en KV64 y en ID32 (plan, fases 2 y 16).
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "DataCore.h"
#include "dc_test.h"

static void check_int(int64_t i) {
    KValue v = kv_int(i);
    assert(kv_is_int(v));
    assert(kv_is_number(v));
    assert(!kv_is_double(v));
    assert(kv_type(v) == TYPE_NUM);
    assert(kv_to_int64(v) == i);
    assert(kv_eq(v, kv_int(i)));
    assert(kv_hash(v) == kv_hash(kv_int(i)));
    DC_RELEASE_IF_AVAILABLE(v);
}

static void check_double(double d) {
    KValue v = kv_double(d);
    assert(kv_is_double(v));
    assert(kv_is_number(v));
    assert(kv_type(v) == TYPE_NUMFL);
    double back = kv_to_number(v);
    if (d != d) {
        assert(back != back);
        assert(!kv_eq(v, v));                // NaN != NaN
    } else {
        assert(back == d);
        assert(signbit(back) == signbit(d)); // conserva -0.0
        assert(kv_eq(v, kv_double(d)));
        assert(kv_hash(v) == kv_hash(kv_double(d)));
    }
    DC_RELEASE_IF_AVAILABLE(v);
}

int main(void) {
    DC_INIT_IF_AVAILABLE();

    // null y booleanos
    KValue n = kv_null();
    assert(kv_is_null(n) && !kv_is_bool(n) && !kv_is_number(n));
    assert(kv_type(n) == TYPE_NULL);
    assert(kv_is_true(kv_bool(true)) && kv_is_false(kv_bool(false)));
    assert(kv_type(KV_TRUE) == TYPE_BOOL_T && kv_type(KV_FALSE) == TYPE_BOOL_F);
    assert(!kv_eq(KV_TRUE, KV_FALSE) && kv_eq(KV_NULL, KV_NULL));
    assert(!kv_eq(KV_NULL, kv_int(0)));      // 0 no es null
    assert(!kv_eq(KV_FALSE, kv_int(0)));
    assert(!kv_is_null(kv_double(0.0)));     // 0.0 no es null
    assert(kv_hash(KV_TRUE) != kv_hash(KV_FALSE));

    // Enteros que son inmediatos en los dos modos (±2^30)
    const int64_t small[] = { 0, 1, -1, 42, -42, 1000000, -1000000,
                              (1 << 30) - 1, -(1 << 30) };
    for (size_t i = 0; i < sizeof small / sizeof *small; i++) check_int(small[i]);
    for (int64_t i = -5000; i <= 5000; i++) check_int(i);

#ifdef DC_TEST_FULL_INT_RANGE
    // Todo el rango de int64_t, incluidos los bordes de los inmediatos de
    // cada modo (31 y 48 bits). Los que no caben van a la arena de números.
    const int64_t big[] = { (INT64_C(1) << 30), -(INT64_C(1) << 30) - 1,
                            (INT64_C(1) << 47) - 1, -(INT64_C(1) << 47),
                            (INT64_C(1) << 47), -(INT64_C(1) << 47) - 1,
                            INT64_C(1) << 52, INT64_MAX, INT64_MIN, INT64_MAX - 1, INT64_MIN + 1 };
    for (size_t i = 0; i < sizeof big / sizeof *big; i++) check_int(big[i]);
    for (int s = 0; s < 63; s++) { check_int(INT64_C(1) << s); check_int(-(INT64_C(1) << s)); }
    // Entero grande y double: kv_eq por valor
    KValue a = kv_int(INT64_C(1) << 52), b = kv_double((double)(INT64_C(1) << 52));
    assert(kv_eq(a, b) && kv_hash(a) == kv_hash(b));
    DC_RELEASE_IF_AVAILABLE(a); DC_RELEASE_IF_AVAILABLE(b);
#endif

    // Doubles: ±0, ±inf, NaN y valores normales
    const double ds[] = { 0.0, -0.0, 1.5, -1.5, 3.141592653589793, 1e300, -1e-300,
                          INFINITY, -INFINITY, NAN, -NAN, 5e-324 };
    for (size_t i = 0; i < sizeof ds / sizeof *ds; i++) check_double(ds[i]);
    assert(kv_eq(kv_double(0.0), kv_double(-0.0)));
    assert(kv_hash(kv_double(0.0)) == kv_hash(kv_double(-0.0)));

    // Enteros y doubles iguales por valor
    assert(kv_eq(kv_int(2), kv_double(2.0)));
    assert(kv_hash(kv_int(2)) == kv_hash(kv_double(2.0)));
    assert(!kv_eq(kv_int(2), kv_double(2.5)));
    assert(kv_to_int64(kv_double(2.9)) == 2);
    assert(kv_to_number(kv_int(-7)) == -7.0);

    puts("test_kvalue_api: OK (" KV_MODEL_NAME ")");
    return 0;
}
