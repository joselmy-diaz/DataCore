/**
 * @file structure.h
 * @brief Estructuras locales de DataCore: array denso, tabla hash y árbol AVL.
 *
 * Son locales (de un heap): no llevan candado. Para compartir entre VMs se
 * usan SharedMap/SharedArray (shared.h) o se congelan con dc_share.
 * Toda escritura sobre una estructura congelada falla y lo registra.
 */
#ifndef DATACORE_STRUCTURE_H
#define DATACORE_STRUCTURE_H

#include "obj.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// Array denso
// ---------------------------------------------------------------------------

typedef struct {
    DcObjHeader obj;
    uint32_t    length;
    uint32_t    capacity;
    KValue*     items;     // cada elemento con su referencia
} DcArray;

KValue   dc_array_new(size_t capacity);
bool     dc_is_array(KValue v);
uint32_t dc_array_len(KValue a);
/** Añade al final (retain del valor). Equivale a insertArray. */
bool     dc_array_push(KValue a, KValue value);
/** Inserta en `index` desplazando (índices negativos desde el final). */
bool     dc_array_insert_at(KValue a, int64_t index, KValue value);
/** Elemento prestado; admite índices negativos; KV_NULL fuera de rango. */
KValue   dc_array_get(KValue a, int64_t index);
/** Reemplaza (retain del nuevo, release del viejo). */
bool     dc_array_set(KValue a, int64_t index, KValue value);
/** Quita y desplaza; entrega la referencia al que llama (KV_NULL si no existe). */
KValue   dc_array_remove(KValue a, int64_t index);
/** Quita el último; entrega la referencia. */
KValue   dc_array_pop(KValue a);
void     dc_array_clear(KValue a);

// ---------------------------------------------------------------------------
// Tabla hash (encadenamiento; capacidad potencia de 2; rehash al 75 %)
// ---------------------------------------------------------------------------

typedef struct {
    DcObjHeader obj;
    uint32_t    count;
    uint32_t    capacity;  // potencia de 2
    DcEntry**   buckets;
    uint32_t    epoch;     // sube al añadir o quitar una clave (ver dc_dict_epoch)
} DcTable;

typedef bool (*DcEntryVisitor)(const char* key, KValue value, void* ud);   // false = parar

KValue   dc_table_new(size_t capacity);
bool     dc_is_table(KValue v);
/** Inserta la entrada (se queda con su referencia). Una clave repetida
 *  reemplaza el valor y la entrada nueva se suelta. */
bool     dc_table_insert(KValue t, KValue entry);
KValue   dc_table_get(KValue t, const char* key);    // prestado; KV_NULL si no está
bool     dc_table_has(KValue t, const char* key);
bool     dc_table_remove(KValue t, const char* key);
uint32_t dc_table_count(KValue t);
/** Visita cada entrada una vez. No modificar la tabla durante la visita. */
void     dc_table_foreach(KValue t, DcEntryVisitor fn, void* ud);

// ---------------------------------------------------------------------------
// Árbol AVL ordenado por clave (strcmp). El nodo es la propia entrada.
// ---------------------------------------------------------------------------

typedef struct {
    DcObjHeader obj;
    uint32_t    size;
    DcEntry*    root;
    uint32_t    epoch;     // sube al añadir una clave (ver dc_dict_epoch)
} DcTree;

KValue   dc_tree_new(void);
bool     dc_is_tree(KValue v);
bool     dc_tree_insert(KValue t, KValue entry);   // como dc_table_insert
KValue   dc_tree_get(KValue t, const char* key);
bool     dc_tree_has(KValue t, const char* key);
uint32_t dc_tree_size(KValue t);
int      dc_tree_height(KValue t);
/** Recorrido en orden de clave. */
void     dc_tree_foreach(KValue t, DcEntryVisitor fn, void* ud);

// ---------------------------------------------------------------------------
// Diccionario genérico: tabla, árbol (o SharedMap, ver shared.h)
// ---------------------------------------------------------------------------

bool     dc_is_dict(KValue v);
/** insertD: la entrada pasa al diccionario. */
bool     dc_dict_insert(KValue dict, KValue entry);
/** Atajo: crea la entrada (clave copiada, retain del valor) e inserta. */
bool     dc_dict_put(KValue dict, const char* key, KValue value);
/** searchD: valor prestado o KV_NULL. */
KValue   dc_dict_get(KValue dict, const char* key);
bool     dc_dict_has(KValue dict, const char* key);
uint32_t dc_dict_count(KValue dict);
void     dc_dict_foreach(KValue dict, DcEntryVisitor fn, void* ud);

/**
 * Celda del valor de una clave, para cachés (p. ej. la VM recuerda dónde está
 * cada variable). El puntero vale mientras la clave siga en el diccionario:
 * cambiar el valor de una clave existente no lo mueve, y quitarla cambia
 * dc_dict_epoch. NULL si la clave no está o si es un SharedMap.
 * Para escribir en la celda: retain del nuevo, release del viejo, y solo si
 * el diccionario no está congelado (dc_is_frozen).
 */
KValue*  dc_dict_cell(KValue dict, const char* key);
#define DC_DICT_CELL 1   // para saber si esta versión las tiene
/** Cambia cada vez que se añade o se quita una clave (0 si no es tabla ni árbol). */
uint32_t dc_dict_epoch(KValue dict);

#ifdef __cplusplus
}
#endif

#endif /* DATACORE_STRUCTURE_H */
