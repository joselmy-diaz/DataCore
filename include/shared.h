/**
 * @file shared.h
 * @brief Heap compartido (plan 3.2.2 y 4.4): dc_share, dc_freeze, SharedMap,
 * SharedArray y root.
 *
 * Invariante: un objeto compartido nunca apunta a un objeto local. Insertar
 * un valor local en un contenedor compartido lo copia y lo congela.
 *
 * Jerarquía de candados (4.3): root primero, después módulos y el resto en
 * orden de ID; nunca se llama a código externo ni se destruye con un
 * candado de contenedor tomado.
 */
#ifndef DATACORE_SHARED_H
#define DATACORE_SHARED_H

#include <pthread.h>
#include "structure.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Inmediato: igual. Compartido: retain. Local: copia profunda congelada
 *  (respeta el aliasing y los ciclos). Devuelve una referencia nueva. */
KValue dc_share(KValue v);
/** Consume la referencia del que llama y devuelve una compartida y congelada.
 *  Si el objeto es una hoja local con lrefs == 1 se mueve sin copiar. */
KValue dc_freeze(KValue v);

// Para tipos registrados por otros módulos: copia de un hijo dentro de una
// función share (respeta el aliasing del grafo que se está copiando).
struct DcShareCtx;
KValue dc_share_child(struct DcShareCtx* ctx, KValue child);
/** Registra la copia antes de copiar los hijos (para ciclos). */
void   dc_share_memo(struct DcShareCtx* ctx, KValue local, KValue copy);

// ---------------------------------------------------------------------------
// SharedMap: diccionario con rwlock y contador de versión
// ---------------------------------------------------------------------------

typedef struct SmNode {
    char*          key;
    uint64_t       hash;
    KValue         value;     // siempre compartido o inmediato
    struct SmNode* next;
} SmNode;

typedef struct {
    DcObjHeader      obj;
    pthread_rwlock_t lock;
    _Atomic uint64_t version;  // +1 en cada escritura (caché de LOAD_VAR)
    uint32_t         count;
    uint32_t         capacity;
    SmNode**         buckets;
} DcSharedMap;

KValue   dc_smap_new(void);
bool     dc_is_smap(KValue v);
/** Comparte el valor (fuera del candado), inserta o reemplaza y suelta el
 *  valor viejo ya sin el candado. */
bool     dc_smap_put(KValue m, const char* key, KValue value);
/** Referencia nueva (retain bajo el candado de lectura) o KV_NULL. */
KValue   dc_smap_get(KValue m, const char* key);
/** Valor prestado, sin retain: solo es seguro si nadie lo reemplaza a la vez. */
KValue   dc_smap_peek(KValue m, const char* key);
bool     dc_smap_has(KValue m, const char* key);
bool     dc_smap_remove(KValue m, const char* key);
uint32_t dc_smap_count(KValue m);
uint64_t dc_smap_version(KValue m);
/** Visita bajo el candado de lectura: el callback no debe escribir en el mapa. */
void     dc_smap_foreach(KValue m, DcEntryVisitor fn, void* ud);

// ---------------------------------------------------------------------------
// SharedArray
// ---------------------------------------------------------------------------

typedef struct {
    DcObjHeader      obj;
    pthread_rwlock_t lock;
    uint32_t         length, capacity;
    KValue*          items;
} DcSharedArray;

KValue   dc_sarray_new(void);
bool     dc_is_sarray(KValue v);
bool     dc_sarray_push(KValue a, KValue value);
KValue   dc_sarray_get(KValue a, int64_t index);     // referencia nueva
bool     dc_sarray_set(KValue a, int64_t index, KValue value);
KValue   dc_sarray_pop(KValue a);                    // referencia del que llama
uint32_t dc_sarray_len(KValue a);

// ---------------------------------------------------------------------------
// root: SharedMap global de módulos (inmortal)
// ---------------------------------------------------------------------------

KValue dc_root(void);

#ifdef __cplusplus
}
#endif

#endif /* DATACORE_SHARED_H */
