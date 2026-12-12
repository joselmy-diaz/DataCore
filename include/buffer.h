/**
 * @file buffer.h
 * @brief Buffers de bytes (plan fase 9).
 *
 * Convención (la que ya usan la VM, bytecode.c y el Server):
 *   head = fin de lo escrito; tail = cursor de lectura.
 *   bufferRead falla si tail + n > head.
 */
#ifndef DATACORE_BUFFER_H
#define DATACORE_BUFFER_H

#include "shared.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Mismo layout que Buffer de kcore.h. */
typedef struct {
    DcObjHeader obj;
    int8_t*     buffer;
    size_t      size;    // capacidad
    size_t      head;    // fin de lo escrito
    size_t      tail;    // cursor de lectura
} DcBuffer;

KValue    dc_buffer_new(size_t size);
bool      dc_is_buffer(KValue v);
/** Acceso directo para bucles calientes (executor). NULL si no es un buffer. */
DcBuffer* dc_buffer_ptr(KValue v);
bool      dc_buffer_write(KValue b, const void* data, size_t n);   // crece si hace falta
bool      dc_buffer_read(KValue b, void* out, size_t n);           // falla si tail + n > head
bool      dc_buffer_peek(KValue b, void* out, size_t n);
bool      dc_buffer_clear(KValue b);
/** Cambia la capacidad conservando los datos (recorta si es menor). */
bool      dc_buffer_resize(KValue b, size_t new_size);
size_t    dc_buffer_size(KValue b);        // capacidad
size_t    dc_buffer_len(KValue b);         // bytes sin leer (head - tail)
bool      dc_buffer_read_file(KValue b, const char* path);
bool      dc_buffer_write_file(KValue b, const char* path);   // escribe lo no leído

// Funciones sobre el puntero (las usa el puente y el código caliente)
bool      dcb_write(DcBuffer* b, const void* data, size_t n);
bool      dcb_read(DcBuffer* b, void* out, size_t n);
bool      dcb_resize(DcBuffer* b, size_t new_size);

// ---------------------------------------------------------------------------
// Buffer circular (tipo aparte). Reserva un byte para distinguir lleno de
// vacío: caben size - 1 bytes.
// ---------------------------------------------------------------------------

typedef struct {
    DcObjHeader obj;
    int8_t*     buffer;
    size_t      size;
    size_t      head;    // siguiente posición de escritura
    size_t      tail;    // siguiente posición de lectura
} DcCBuffer;

KValue dc_cbuffer_new(size_t size);
bool   dc_is_cbuffer(KValue v);
bool   dc_cbuffer_put(KValue cb, int8_t byte, bool at_start);
bool   dc_cbuffer_write(KValue cb, const void* data, size_t n);
bool   dc_cbuffer_read(KValue cb, void* out, size_t n);
bool   dc_cbuffer_peek(KValue cb, void* out, size_t n);
bool   dc_cbuffer_empty(KValue cb);
size_t dc_cbuffer_len(KValue cb);
size_t dc_cbuffer_space(KValue cb);

#ifdef __cplusplus
}
#endif

#endif
