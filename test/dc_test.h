// Ayudas comunes de los tests de DataCore.
#ifndef DC_TEST_H
#define DC_TEST_H
#include "DataCore.h"
#define DC_RELEASE_IF_AVAILABLE(v) dc_release(v)
#define DC_INIT_IF_AVAILABLE()     dc_init()
// Desde la fase 5 hay arena de números: probar todo el rango de int64_t
#define DC_TEST_FULL_INT_RANGE 1
#endif
