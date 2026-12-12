/**
 * @file obj.h
 * @brief Valores de DataCore: números, strings, entradas, tiempo y funciones.
 *
 * Todos los objetos empiezan con DcObjHeader (un byte de tipo). El puente
 * Obj* de las fases 12–14 se borró en la fase 15.
 */
#ifndef DATACORE_OBJ_H
#define DATACORE_OBJ_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "kvalue.h"
#include "arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Cabecera común de los objetos de la arena. */
typedef struct { _Atomic uint8_t type; } DcObjHeader;

// ---------------------------------------------------------------------------
// Números (arena de números, plan 5.5)
// ---------------------------------------------------------------------------

typedef struct { DcObjHeader obj; int64_t value; } DcInt64;     // TYPE_INT64
typedef struct { DcObjHeader obj; double  value; } DcDouble;    // TYPE_NUMFL (caja)

/** Copia congelada en el heap compartido (los números son inmutables). */
KValue dc_num_share(KValue v);

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------

/** Mismo layout que ObjString de kcore.h. `chars` va en su propio malloc. */
typedef struct {
    DcObjHeader obj;
    size_t      length;
    size_t      capacity;
    char*       chars;
} DcString;

KValue      dc_string_new(const char* s);
KValue      dc_string_new_len(const char* s, size_t len);
/** "" si el valor no es un string. Válido mientras el string viva y no cambie. */
const char* dc_string_chars(KValue v);
size_t      dc_string_len(KValue v);
/** Cambia el contenido. Falla sobre strings congelados o compartidos. */
bool        dc_string_set(KValue v, const char* s);
bool        dc_string_append(KValue v, const char* s, size_t len);
/** Nuevo string a + b. */
KValue      dc_string_concat(KValue a, KValue b);
bool        dc_is_string(KValue v);

// ---------------------------------------------------------------------------
// Entradas (clave + valor). Son también el nodo de tablas hash y árboles.
// ---------------------------------------------------------------------------

typedef struct DcEntry {
    DcObjHeader     obj;
    char*           key;      // strdup de la clave
    KValue          value;    // con su referencia (retain)
    struct DcEntry* next;     // cadena del bucket (tabla hash)
    struct DcEntry* left;     // hijos (árbol AVL)
    struct DcEntry* right;
    int32_t         height;
    uint64_t        hash;     // dc_hash(key)
} DcEntry;

/** Copia la clave y hace retain del valor. */
KValue      dc_entry_new(const char* key, KValue value);
const char* dc_entry_key(KValue entry);
/** El valor sin referencia nueva (prestado mientras la entrada viva). */
KValue      dc_entry_value(KValue entry);
/** Reemplaza el valor (retain del nuevo, release del viejo). */
void        dc_entry_set_value(KValue entry, KValue value);

// ---------------------------------------------------------------------------
// Tiempo
// ---------------------------------------------------------------------------

typedef struct { DcObjHeader obj; struct timespec ts; } DcTime;

/** Ahora (CLOCK_REALTIME). */
KValue dc_time_new(void);
double dc_time_seconds(KValue v);
/** ts = ahora + segundos + nanos, normalizando tv_nsec a [0, 1e9). */
void   dc_time_set_future(KValue v, int64_t seconds, int64_t nanos);
bool   dc_time_get(KValue v, struct timespec* out);

// ---------------------------------------------------------------------------
// Funciones
// ---------------------------------------------------------------------------

struct KContext;
/** Función nativa (plan 5.3): recibe valores del heap de la VM que llama. */
typedef KValue (*DcFun)(struct KContext* ctx, KValue args, KValue self);

/** DC_FUN_ABI_LEGACY (1) era la firma Obj* del puente; ya no se crea. */
enum { DC_FUN_ABI_KVALUE = 2, DC_FUN_ABI_LEGACY = 1 };

typedef struct {
    DcObjHeader obj;
    void*       fn;       // DcFun
    uint8_t     abi;      // DC_FUN_ABI_*
} DcFunction;

KValue dc_function_new(DcFun fn);
DcFun  dc_function_get(KValue v);

/** Función definida en el programa (offset en el bytecode y parámetros). */
typedef struct {
    DcObjHeader obj;
    _Atomic int reference;   // sin uso (compatibilidad con ObjR)
    size_t      bytecode_offset;
    int         param_count;
    char**      param_names;  // cada nombre y el array en malloc; se liberan al destruir
} DcUserFunction;

KValue dc_user_function_new(size_t bytecode_offset, int param_count, const char* const* names);

// ---------------------------------------------------------------------------
// Varios
// ---------------------------------------------------------------------------

/** Nombre legible de un tipo lógico ("number", "string", ...). */
const char* dc_kind_name(KValue v);

#ifdef __cplusplus
}
#endif

#endif /* DATACORE_OBJ_H */
