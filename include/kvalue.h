/**
 * @file kvalue.h
 * @brief API pública única de valores de Kintsugi (plan 5.1 y 5.5).
 *
 * Un KValue es un inmediato (null, bool, entero, double según el modo) o un
 * handle a un objeto de la arena. El formato de los bits depende del modo
 * elegido al compilar (KINTSUGI_VALUE_MODEL = KV64 | ID32) y solo lo conocen
 * kvalue_kv64.h y kvalue_id32.h.
 *
 * Reglas de portabilidad (obligatorias, ver CONTRIBUTING.md):
 *  1. Nadie lee .bits ni supone sizeof(KValue) fuera de kvalue_*.h.
 *  2. Siempre dc_retain/dc_release, también con números.
 *  3. Igualdad con kv_eq y hash con kv_hash, nunca comparando bits.
 *  4. kv_int decide si un entero es inmediato; el código no supone rangos.
 *  5. El serializador escribe valores, nunca handles.
 *  6. Los plugins solo usan kvalue.h y la API de KContext.
 */
#ifndef KINTSUGI_KVALUE_H
#define KINTSUGI_KVALUE_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "dc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(KINTSUGI_VALUE_MODEL_ID32)
#  include "kvalue_id32.h"
#elif defined(KINTSUGI_VALUE_MODEL_KV64) || !defined(KINTSUGI_VALUE_MODEL_ID32)
#  ifndef KINTSUGI_VALUE_MODEL_KV64
#    define KINTSUGI_VALUE_MODEL_KV64 1
#  endif
#  include "kvalue_kv64.h"
#endif

// ---------------------------------------------------------------------------
// API común a los dos modos. Cada kvalue_*.h define:
//   KValue, KV_NULL, KV_TRUE, KV_FALSE, KV_MODEL_NAME,
//   kv__is_imm_int, kv__imm_int_get, kv__imm_int_fits, kv__make_imm_int,
//   kv__is_imm_double, kv__imm_double_get, kv_double,
//   kv_is_handle, kv_handle_type, kv_handle_gen, kv_handle_index,
//   kv_handle_shared, kv_make_handle, kv__identical,
//   KV_GEN_BITS, KV_INDEX_BITS, KV_MAX_INDEX, KV_GEN_MASK
// ---------------------------------------------------------------------------

/** Números que no caben como inmediato: los guarda la arena de números. */
KValue   dc_num_box_int64(int64_t i);
KValue   dc_num_box_double(double d);
int64_t  dc_num_unbox_int64(KValue v);
double   dc_num_unbox_double(KValue v);
/** Igualdad de objetos (strings por contenido; el resto por identidad). */
bool     dc_obj_eq(KValue a, KValue b);
uint64_t dc_obj_hash(KValue v);

static inline KValue kv_null(void)        { return KV_NULL; }
static inline KValue kv_bool(bool b)      { return b ? KV_TRUE : KV_FALSE; }
static inline bool   kv_is_null(KValue v) { return kv__identical(v, KV_NULL); }
static inline bool   kv_is_true(KValue v) { return kv__identical(v, KV_TRUE); }
static inline bool   kv_is_false(KValue v){ return kv__identical(v, KV_FALSE); }
static inline bool   kv_is_bool(KValue v) { return kv_is_true(v) || kv_is_false(v); }

/** Entero: inmediato si cabe, si no un TYPE_INT64 en la arena de números. */
static inline KValue kv_int(int64_t i) {
    if (kv__imm_int_fits(i)) return kv__make_imm_int(i);
    return dc_num_box_int64(i);
}

static inline bool kv_is_int(KValue v) {
    return kv__is_imm_int(v) || (kv_is_handle(v) && kv_handle_type(v) == TYPE_INT64);
}

static inline bool kv_is_double(KValue v) {
    return kv__is_imm_double(v) || (kv_is_handle(v) && kv_handle_type(v) == TYPE_NUMFL);
}

static inline bool kv_is_number(KValue v) { return kv_is_int(v) || kv_is_double(v); }

/** Tipo lógico del valor: TYPE_NULL, TYPE_BOOL_*, TYPE_NUM, TYPE_NUMFL o el del objeto. */
static inline uint8_t kv_type(KValue v) {
    if (kv__is_imm_double(v)) return TYPE_NUMFL;
    if (kv__is_imm_int(v))    return TYPE_NUM;
    if (kv_is_handle(v)) {
        uint8_t t = kv_handle_type(v);
        if (t == TYPE_INT64) return TYPE_NUM;
        return t;
    }
    if (kv_is_true(v))  return TYPE_BOOL_T;
    if (kv_is_false(v)) return TYPE_BOOL_F;
    return TYPE_NULL;
}

static inline int64_t kv_to_int64(KValue v) {
    if (kv__is_imm_int(v)) return kv__imm_int_get(v);
    if (kv__is_imm_double(v)) {
        double d = kv__imm_double_get(v);
        if (d != d) return 0;
        if (d >= 9223372036854775807.0) return INT64_MAX;
        if (d <= -9223372036854775808.0) return INT64_MIN;
        return (int64_t)d;
    }
    if (kv_is_handle(v)) {
        if (kv_handle_type(v) == TYPE_INT64) return dc_num_unbox_int64(v);
        if (kv_handle_type(v) == TYPE_NUMFL) {
            double d = dc_num_unbox_double(v);
            if (d != d) return 0;
            if (d >= 9223372036854775807.0) return INT64_MAX;
            if (d <= -9223372036854775808.0) return INT64_MIN;
            return (int64_t)d;
        }
    }
    if (kv_is_true(v)) return 1;
    return 0;
}

static inline double kv_to_number(KValue v) {
    if (kv__is_imm_double(v)) return kv__imm_double_get(v);
    if (kv__is_imm_int(v))    return (double)kv__imm_int_get(v);
    if (kv_is_handle(v)) {
        if (kv_handle_type(v) == TYPE_INT64) return (double)dc_num_unbox_int64(v);
        if (kv_handle_type(v) == TYPE_NUMFL) return dc_num_unbox_double(v);
    }
    if (kv_is_true(v)) return 1.0;
    return 0.0;
}

/** Igualdad de valores: números por valor (1 == 1.0), strings por contenido. */
static inline bool kv_eq(KValue a, KValue b) {
    bool na = kv_is_number(a), nb = kv_is_number(b);
    if (na || nb) {
        if (!(na && nb)) return false;
        if (kv_is_int(a) && kv_is_int(b)) return kv_to_int64(a) == kv_to_int64(b);
        if (kv_is_int(a) != kv_is_int(b)) {
            // entero contra double: iguales solo si el double es exactamente ese entero
            int64_t i = kv_is_int(a) ? kv_to_int64(a) : kv_to_int64(b);
            double  d = kv_is_int(a) ? kv_to_number(b) : kv_to_number(a);
            return d == (double)i && d >= -9223372036854775808.0 && d < 9223372036854775808.0
                   && (int64_t)d == i;
        }
        return kv_to_number(a) == kv_to_number(b);   // NaN != NaN
    }
    if (kv__identical(a, b)) return true;
    if (kv_is_handle(a) && kv_is_handle(b)) return dc_obj_eq(a, b);
    return false;
}

static inline uint64_t kv__mix64(uint64_t x) {
    x ^= x >> 33; x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ull;
    x ^= x >> 33; return x;
}

/** Hash coherente con kv_eq: si kv_eq(a, b) entonces kv_hash(a) == kv_hash(b). */
static inline uint64_t kv_hash(KValue v) {
    if (kv_is_number(v)) {
        if (kv_is_int(v)) return kv__mix64((uint64_t)kv_to_int64(v));
        double d = kv_to_number(v);
        if (d == 0.0) return kv__mix64(0);                         // +0 y -0
        if (d >= -9223372036854775808.0 && d < 9223372036854775808.0 && (double)(int64_t)d == d)
            return kv__mix64((uint64_t)(int64_t)d);                // 2.0 == 2
        uint64_t u; memcpy(&u, &d, sizeof u);
        return kv__mix64(u ^ 0x9e3779b97f4a7c15ull);
    }
    if (kv_is_handle(v)) return dc_obj_hash(v);
    if (kv_is_true(v))  return kv__mix64(0x1001);
    if (kv_is_false(v)) return kv__mix64(0x1002);
    return kv__mix64(0x1000);   // null
}

/** Identidad: el mismo inmediato o el mismo handle (no compara contenido). */
static inline bool kv_same(KValue a, KValue b) { return kv__identical(a, b); }

// Protección contra mezclas de modos: cada unidad de compilación que incluye
// kvalue.h referencia el símbolo de su modo. Si DataCore se compiló en otro
// modo, el enlace falla en vez de corromper valores en ejecución.
#if defined(KINTSUGI_VALUE_MODEL_ID32)
extern const int kintsugi_value_model_id32;
__attribute__((used)) static const int* const kv__model_guard = &kintsugi_value_model_id32;
#else
extern const int kintsugi_value_model_kv64;
__attribute__((used)) static const int* const kv__model_guard = &kintsugi_value_model_kv64;
#endif

#ifdef __cplusplus
}
#endif

#endif /* KINTSUGI_KVALUE_H */
