/**
 * @file print.h
 * @brief Impresión de valores (plan fase 11).
 *
 * printObjf imprime sin salto de línea y printObj con "\n" (antes estaban al
 * revés respecto a kcore.h). Los colores solo se usan si la salida es una
 * terminal. Un handle inválido se imprime como <handle liberado ...>.
 */
#ifndef DATACORE_PRINT_H
#define DATACORE_PRINT_H

#include <stdio.h>
#include "kvalue.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Sin salto de línea. */
void  dc_fprint(FILE* out, KValue v);
/** Con salto de línea. */
void  dc_fprintln(FILE* out, KValue v);
/** printObjf: stdout, sin salto de línea. */
void  dc_printf(KValue v);
/** printObj: stdout, con salto de línea. */
void  dc_print(KValue v);
/** Representación sin colores en un string nuevo (malloc; lo libera el que llama). */
char* dc_to_cstring(KValue v);
/** Fuerza o quita los colores (por defecto: según isatty). -1 = automático. */
void  dc_print_set_colors(int mode);

#ifdef __cplusplus
}
#endif

#endif
