/**
 * @file serializer.h
 * @brief Serialización binaria de valores (plan fase 10).
 *
 * Escribe valores, nunca handles: el formato no depende del modo (KV64/ID32).
 * Formato (todo lo que no es un byte va en varint):
 *   [tipo:int8] seguido de
 *     NULL/BOOL_F/BOOL_T : nada
 *     NUM                : varint zigzag de 64 bits
 *     NUMFL              : 8 bytes (double, little endian)
 *     TIME               : varint zigzag segundos, varint nanosegundos
 *     STRING             : varint longitud + bytes
 *     ENTRY              : varint longitud clave + clave + valor (con su tipo)
 *     ARRAY              : varint n + n valores
 *     AVL_TREE/HASH_TABLE: varint n + n × (varint longitud clave + clave + valor)
 *     BUFFER             : varint longitud + bytes (los no leídos)
 *
 * Contrato asimétrico heredado (se conserva): para leer, el que llama ya leyó
 * el byte de tipo; para escribir, setDate escribe el byte de tipo él mismo.
 */
#ifndef DATACORE_SERIALIZER_H
#define DATACORE_SERIALIZER_H

#include "buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DC_SERIAL_MAX_DEPTH 200

/** Escribe [tipo][valor]. Falla con tipos no serializables (canales...). */
bool   dc_serialize(DcBuffer* buf, KValue v);
/** Lee un valor del tipo dado (el byte de tipo ya se leyó). Comprueba cada
 *  lectura: con datos truncados o corruptos devuelve false sin colgarse. */
bool   dc_deserialize(DcBuffer* buf, int8_t type, KValue* out);
/** Lee [tipo][valor]. */
bool   dc_deserialize_any(DcBuffer* buf, KValue* out);

// Varints (los usa también el emisor de bytecode)
bool   dc_write_varint(DcBuffer* buf, uint64_t v);
bool   dc_read_varint(DcBuffer* buf, uint64_t* v);
static inline uint64_t dc_zigzag(int64_t n)    { return ((uint64_t)n << 1) ^ (uint64_t)(n >> 63); }
static inline int64_t  dc_unzigzag(uint64_t n) { return (int64_t)(n >> 1) ^ -(int64_t)(n & 1); }

/** Serializador de un tipo registrado (Interpreter, VM, plugins). */
typedef bool (*DcSerializeFn)(DcBuffer* buf, KValue v, int depth);
typedef bool (*DcDeserializeFn)(DcBuffer* buf, KValue* out, int depth);
bool   dc_serializer_register(uint8_t type, DcSerializeFn ser, DcDeserializeFn deser);
/** Para serializadores propios: hijos con control de profundidad. */
bool   dc_serialize_child(DcBuffer* buf, KValue v, int depth);
bool   dc_deserialize_child(DcBuffer* buf, KValue* out, int depth);

#ifdef __cplusplus
}
#endif

#endif
