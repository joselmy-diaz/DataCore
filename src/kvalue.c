/**
 * @file kvalue.c
 * @brief Símbolos de protección de modo (plan 5.5).
 */
#include "kvalue.h"

#if defined(KINTSUGI_VALUE_MODEL_ID32)
const int kintsugi_value_model_id32 = 32;
#else
const int kintsugi_value_model_kv64 = 64;
#endif
