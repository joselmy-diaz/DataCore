/**
 * @file kvalue_kv64.h
 * @brief Modo KV64: KValue de 64 bits con NaN-boxing (plan 5.1).
 *
 * No incluir directamente: usar kvalue.h.
 *
 *  - double: cualquier patrón cuyos 13 bits altos no sean todos 1.
 *  - Etiquetados: 0xFFF8 | etiqueta(3 bits, 48–50) | carga de 48 bits.
 *      KT_SPECIAL: null (0), false (1), true (2)
 *      KT_INT:     entero de 48 bits con signo
 *      KT_HANDLE:  [tipo 8][S 1][gen 11][índice 28]
 *  - Todo NaN se normaliza a 0x7FF8000000000000 (positivo), que nunca
 *    coincide con un valor etiquetado.
 */
#ifndef KINTSUGI_KVALUE_KV64_H
#define KINTSUGI_KVALUE_KV64_H

#ifndef KINTSUGI_KVALUE_H
#  error "Incluye kvalue.h, no kvalue_kv64.h"
#endif

typedef struct { uint64_t bits; } KValue;

#define KV_MODEL_NAME  "KV64"

#define KV_QNAN       0xFFF8000000000000ull
#define KV_TAG_MASK   0xFFFF000000000000ull
#define KV_TAG(t)     (KV_QNAN | ((uint64_t)(t) << 48))
#define KV_PAYLOAD_MASK 0x0000FFFFFFFFFFFFull
enum { KT_SPECIAL = 1, KT_INT = 2, KT_HANDLE = 3 };

#define KV_NULL  ((KValue){ KV_TAG(KT_SPECIAL) | 0 })
#define KV_FALSE ((KValue){ KV_TAG(KT_SPECIAL) | 1 })
#define KV_TRUE  ((KValue){ KV_TAG(KT_SPECIAL) | 2 })

#define KV_GEN_BITS    11u
#define KV_INDEX_BITS  28u
#define KV_GEN_MASK    ((1u << KV_GEN_BITS) - 1u)
#define KV_MAX_INDEX   ((1u << KV_INDEX_BITS) - 1u)   /* el índice 0 está reservado */
#define KV_HAS_SHARED_BIT 1

#define KV_INT_MIN  (-(INT64_C(1) << 47))
#define KV_INT_MAX  ((INT64_C(1) << 47) - 1)

static inline bool kv__identical(KValue a, KValue b) { return a.bits == b.bits; }

static inline bool kv__is_imm_double(KValue v) { return (v.bits & KV_QNAN) != KV_QNAN; }
static inline double kv__imm_double_get(KValue v) { double d; memcpy(&d, &v.bits, 8); return d; }

/** double inmediato; los NaN de cualquier signo o carga se normalizan. */
static inline KValue kv_double(double d) {
    KValue v;
    if (d != d) { v.bits = 0x7FF8000000000000ull; return v; }
    memcpy(&v.bits, &d, 8);
    return v;
}

static inline bool kv__is_imm_int(KValue v) { return (v.bits & KV_TAG_MASK) == KV_TAG(KT_INT); }
static inline int64_t kv__imm_int_get(KValue v) { return (int64_t)(v.bits << 16) >> 16; }
static inline bool kv__imm_int_fits(int64_t i) { return i >= KV_INT_MIN && i <= KV_INT_MAX; }
static inline KValue kv__make_imm_int(int64_t i) {
    KValue v = { KV_TAG(KT_INT) | ((uint64_t)i & KV_PAYLOAD_MASK) };
    return v;
}

static inline bool kv_is_handle(KValue v) { return (v.bits & KV_TAG_MASK) == KV_TAG(KT_HANDLE); }
static inline uint8_t  kv_handle_type(KValue v)   { return (uint8_t)((v.bits >> 40) & 0xFF); }
static inline bool     kv_handle_shared(KValue v) { return (v.bits >> 39) & 1u; }
static inline uint32_t kv_handle_gen(KValue v)    { return (uint32_t)((v.bits >> 28) & KV_GEN_MASK); }
static inline uint32_t kv_handle_index(KValue v)  { return (uint32_t)(v.bits & KV_MAX_INDEX); }

static inline KValue kv_make_handle(uint8_t type, bool shared, uint32_t gen, uint32_t index) {
    KValue v = { KV_TAG(KT_HANDLE)
                 | ((uint64_t)type << 40)
                 | ((uint64_t)(shared ? 1u : 0u) << 39)
                 | ((uint64_t)(gen & KV_GEN_MASK) << 28)
                 | ((uint64_t)index & KV_MAX_INDEX) };
    return v;
}

#endif /* KINTSUGI_KVALUE_KV64_H */
