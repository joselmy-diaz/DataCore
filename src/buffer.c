/**
 * @file buffer.c
 * @brief Buffers lineales y circulares (plan fase 9).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "buffer.h"
#include "logging.h"

// ---------------------------------------------------------------------------
// Lineal
// ---------------------------------------------------------------------------

bool dc_is_buffer(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_BUFFER; }

void dc__buffer_destroy(void* obj, KValue self) {
    DcBuffer* b = obj;
    free(b->buffer);
    b->buffer = NULL;
    b->size = b->head = b->tail = 0;
}

KValue dc_buffer_new(size_t size) {
    dc_init();
    DcBuffer* b;
    KValue v = arena_alloc(TYPE_BUFFER, (void**)&b);
    if (!b) return KV_NULL;
    atomic_init(&b->obj.type, TYPE_BUFFER);
    b->buffer = malloc(size ? size : 1);
    if (!b->buffer) {   // la memoria del slot es de la arena: solo soltarlo
        dc_release(v);
        return KV_NULL;
    }
    b->size = size;
    return v;
}

DcBuffer* dc_buffer_ptr(KValue v) {
    if (!dc_is_buffer(v)) return NULL;
    if (dc_slot_flags(v) & SLOT_FROZEN) return NULL;   // el acceso directo escribe
    return arena_get(v);
}

static DcBuffer* readable(KValue v) { return dc_is_buffer(v) ? arena_get(v) : NULL; }

bool dcb_resize(DcBuffer* b, size_t n) {
    if (!b) return false;
    int8_t* nb = realloc(b->buffer, n ? n : 1);
    if (!nb) return false;
    b->buffer = nb;
    b->size = n;
    if (b->head > n) b->head = n;
    if (b->tail > b->head) b->tail = b->head;
    return true;
}

bool dcb_write(DcBuffer* b, const void* data, size_t n) {
    if (!b || (!data && n)) return false;
    if (n > SIZE_MAX - b->head) return false;
    if (b->head + n > b->size) {
        size_t ns = b->size ? b->size : 16;
        while (ns < b->head + n) ns = ns > SIZE_MAX / 2 ? b->head + n : ns * 2;
        if (!dcb_resize(b, ns)) return false;
    }
    if (n) memcpy(b->buffer + b->head, data, n);
    b->head += n;
    return true;
}

bool dcb_read(DcBuffer* b, void* out, size_t n) {
    if (!b || (!out && n)) return false;
    if (b->tail > b->head || n > b->head - b->tail) return false;
    if (n) memcpy(out, b->buffer + b->tail, n);
    b->tail += n;
    return true;
}

bool dc_buffer_write(KValue v, const void* data, size_t n) { return dcb_write(dc_buffer_ptr(v), data, n); }
bool dc_buffer_read(KValue v, void* out, size_t n)         { return dcb_read(dc_buffer_ptr(v), out, n); }

bool dc_buffer_peek(KValue v, void* out, size_t n) {
    DcBuffer* b = readable(v);
    if (!b || (!out && n) || n > b->head - b->tail) return false;
    memcpy(out, b->buffer + b->tail, n);
    return true;
}

bool dc_buffer_clear(KValue v) {
    DcBuffer* b = dc_buffer_ptr(v);
    if (!b) return false;
    b->head = b->tail = 0;
    return true;
}

bool dc_buffer_resize(KValue v, size_t n) { return dcb_resize(dc_buffer_ptr(v), n); }

size_t dc_buffer_size(KValue v) { DcBuffer* b = readable(v); return b ? b->size : 0; }
size_t dc_buffer_len(KValue v)  { DcBuffer* b = readable(v); return b ? b->head - b->tail : 0; }

bool dc_buffer_read_file(KValue v, const char* path) {
    DcBuffer* b = dc_buffer_ptr(v);
    if (!b || !path) return false;
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    int8_t chunk[8192];
    size_t n;
    bool ok = true;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (!dcb_write(b, chunk, n)) { ok = false; break; }
    }
    if (ferror(f)) ok = false;
    fclose(f);
    return ok;
}

bool dc_buffer_write_file(KValue v, const char* path) {
    DcBuffer* b = readable(v);
    if (!b || !path) return false;
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    size_t len = b->head - b->tail;
    bool ok = fwrite(b->buffer + b->tail, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    return ok;
}

KValue dc__share_buffer(KValue v, struct DcShareCtx* ctx) {
    DcBuffer* src = readable(v);
    DcBuffer* b;
    KValue c = arena_alloc_shared(TYPE_BUFFER, (void**)&b);
    if (!b || !src) return KV_NULL;
    atomic_init(&b->obj.type, TYPE_BUFFER);
    b->buffer = malloc(src->size ? src->size : 1);
    if (!b->buffer) { dc_release(c); return KV_NULL; }
    memcpy(b->buffer, src->buffer, src->head);
    b->size = src->size;
    b->head = src->head;
    b->tail = src->tail;
    dc_slot_add_flags(c, SLOT_FROZEN);
    dc_share_memo(ctx, v, c);
    return c;
}

// ---------------------------------------------------------------------------
// Circular
// ---------------------------------------------------------------------------

bool dc_is_cbuffer(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_CBUFFER; }

void dc__cbuffer_destroy(void* obj, KValue self) {
    DcCBuffer* b = obj;
    free(b->buffer);
    b->buffer = NULL;
}

KValue dc_cbuffer_new(size_t size) {
    dc_init();
    if (size < 2) size = 2;
    DcCBuffer* b;
    KValue v = arena_alloc(TYPE_CBUFFER, (void**)&b);
    if (!b) return KV_NULL;
    atomic_init(&b->obj.type, TYPE_CBUFFER);
    b->buffer = calloc(size, 1);
    if (!b->buffer) { dc_release(v); return KV_NULL; }
    b->size = size;
    return v;
}

static DcCBuffer* cb_get(KValue v) {
    if (!dc_is_cbuffer(v) || (dc_slot_flags(v) & SLOT_FROZEN)) return NULL;
    return arena_get(v);
}

static bool cb_full(DcCBuffer* b) { return (b->head + 1) % b->size == b->tail; }

size_t dc_cbuffer_len(KValue v) {
    DcCBuffer* b = cb_get(v);
    return b ? (b->head + b->size - b->tail) % b->size : 0;
}

size_t dc_cbuffer_space(KValue v) {
    DcCBuffer* b = cb_get(v);
    return b ? b->size - 1 - dc_cbuffer_len(v) : 0;
}

bool dc_cbuffer_empty(KValue v) {
    DcCBuffer* b = cb_get(v);
    return !b || b->head == b->tail;
}

bool dc_cbuffer_put(KValue v, int8_t byte, bool at_start) {
    DcCBuffer* b = cb_get(v);
    if (!b || cb_full(b)) return false;
    if (at_start) {
        b->tail = (b->tail + b->size - 1) % b->size;
        b->buffer[b->tail] = byte;
    } else {
        b->buffer[b->head] = byte;
        b->head = (b->head + 1) % b->size;
    }
    return true;
}

bool dc_cbuffer_write(KValue v, const void* data, size_t n) {
    DcCBuffer* b = cb_get(v);
    if (!b || (!data && n) || n > dc_cbuffer_space(v)) return false;   // todo o nada
    for (size_t i = 0; i < n; i++) dc_cbuffer_put(v, ((const int8_t*)data)[i], false);
    return true;
}

bool dc_cbuffer_peek(KValue v, void* out, size_t n) {
    DcCBuffer* b = cb_get(v);
    if (!b || (!out && n) || n > dc_cbuffer_len(v)) return false;
    size_t t = b->tail;
    for (size_t i = 0; i < n; i++) { ((int8_t*)out)[i] = b->buffer[t]; t = (t + 1) % b->size; }
    return true;
}

bool dc_cbuffer_read(KValue v, void* out, size_t n) {
    if (!dc_cbuffer_peek(v, out, n)) return false;
    DcCBuffer* b = cb_get(v);
    b->tail = (b->tail + n) % b->size;
    return true;
}
