/**
 * @file chaos.h
 * @brief Modo caos (plan fase 15): con -DDC_CHAOS=ON se cede la CPU al azar
 *        dentro de las secciones críticas para forzar intercalados raros.
 *        Sin la opción, DC_CHAOS_YIELD() no hace nada.
 */
#ifndef DATACORE_CHAOS_H
#define DATACORE_CHAOS_H

#ifdef DC_CHAOS
#include <sched.h>
#include <stdint.h>
static inline void dc__chaos_yield(void) {
    static _Thread_local uint32_t seed = 0;
    if (seed == 0) seed = (uint32_t)(uintptr_t)&seed | 1u;   // distinta por hilo
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;  // xorshift32
    if ((seed & 3u) == 0) sched_yield();                         // ~1 de cada 4
}
#define DC_CHAOS_YIELD() dc__chaos_yield()
#else
#define DC_CHAOS_YIELD() ((void)0)
#endif

#endif
