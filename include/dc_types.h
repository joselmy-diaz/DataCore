/**
 * @file dc_types.h
 * @brief Códigos de tipo de DataCore y rangos reservados (plan 5.2).
 *
 * Rangos: 0–31 DataCore, 32–63 Interpreter, 64–95 VM, 96–127 Server,
 * 128–255 plugins (dc_type_alloc).
 */
#ifndef DATACORE_TYPES_H
#define DATACORE_TYPES_H

typedef enum {
    TYPE_NULL           = 0,
    TYPE_BOOL_F         = 1,
    TYPE_BOOL_T         = 2,
    TYPE_NUM            = 3,   // entero (inmediato o TYPE_INT64 en la arena)
    TYPE_NUMFL          = 4,   // double (inmediato en KV64, arena en ID32)
    TYPE_TIME           = 5,
    TYPE_ENTRY          = 6,
    TYPE_STRING         = 7,
    TYPE_ARRAY          = 8,
    TYPE_AVL_TREE       = 9,
    TYPE_HASH_TABLE     = 10,
    TYPE_FUNCTION       = 11,
    TYPE_BUFFER         = 12,
    TYPE_USER_FUNCTION  = 13,
    TYPE_ENTRY_NODE     = 14,  // reservado (el nodo del árbol es la entrada)
    TYPE_INT64          = 15,  // entero que no cabe como inmediato
    TYPE_SHARED_MAP     = 16,
    TYPE_SHARED_ARRAY   = 17,
    TYPE_CHANNEL        = 18,
    TYPE_CBUFFER        = 19,  // buffer circular
    TYPE_BOX            = 20,  // reservado (era la caja del puente Obj*, fases 12–14)
    TYPE_FOREIGN        = 21,  // reservado

    DC_TYPE_DATACORE_LAST    = 31,
    DC_TYPE_INTERPRETER_FIRST = 32,
    DC_TYPE_INTERPRETER_LAST  = 63,
    DC_TYPE_VM_FIRST          = 64,
    DC_TYPE_VM_LAST           = 95,
    DC_TYPE_SERVER_FIRST      = 96,
    DC_TYPE_SERVER_LAST       = 127,
    DC_TYPE_PLUGIN_FIRST      = 128,
    DC_TYPE_PLUGIN_LAST       = 255,
} TypeObjs;

#endif
