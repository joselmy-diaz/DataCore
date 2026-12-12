// Fase 9: buffers. Reúne los casos de los viejos bufferTest.c y
// circularBufferTest.c sobre la API nueva.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "DataCore.h"

static void linear(void) {
    // Creación
    KValue b = dc_buffer_new(100);
    DcBuffer* p = dc_buffer_ptr(b);
    assert(p && p->size == 100 && p->head == 0 && p->tail == 0 && p->buffer);
    assert(kv_type(b) == TYPE_BUFFER);

    // Convención head/tail
    const char* msg = "Hello, World!";
    size_t n = strlen(msg) + 1;
    assert(dc_buffer_write(b, msg, n));
    assert(p->head == n && p->tail == 0 && dc_buffer_len(b) == n);
    char out[32] = {0};
    assert(dc_buffer_peek(b, out, 5) && p->tail == 0);
    assert(dc_buffer_read(b, out, n) && strcmp(out, msg) == 0);
    assert(p->tail == n && dc_buffer_len(b) == 0);

    // Leer más de lo escrito falla (y no mueve el cursor)
    assert(!dc_buffer_read(b, out, 1));
    assert(dc_buffer_write(b, "ab", 2));
    assert(!dc_buffer_read(b, out, 3) && p->tail == n);
    assert(dc_buffer_read(b, out, 2));

    // Clear
    assert(dc_buffer_clear(b) && p->head == 0 && p->tail == 0);

    // Crecer al escribir y cambiar el tamaño conservando los datos
    KValue r = dc_buffer_new(4);
    for (int i = 0; i < 1000; i++) assert(dc_buffer_write(r, &i, sizeof i));
    assert(dc_buffer_size(r) >= 4000 && dc_buffer_len(r) == 4000);
    assert(dc_buffer_resize(r, 8000));
    int x;
    for (int i = 0; i < 1000; i++) assert(dc_buffer_read(r, &x, sizeof x) && x == i);
    KValue r2 = dc_buffer_new(50);
    dc_buffer_write(r2, "0123456789", 10);
    assert(dc_buffer_resize(r2, 200) && memcmp(dc_buffer_ptr(r2)->buffer, "0123456789", 10) == 0);
    assert(dc_buffer_resize(r2, 5) && dc_buffer_ptr(r2)->head == 5);   // recorta

    // Ida y vuelta a un archivo
    char path[] = "/tmp/dc_buffer_XXXXXX";
    int fd = mkstemp(path);
    close(fd);
    KValue w = dc_buffer_new(8);
    for (int i = 0; i < 5000; i++) { uint8_t c = (uint8_t)(i * 31); dc_buffer_write(w, &c, 1); }
    assert(dc_buffer_write_file(w, path));
    KValue rd = dc_buffer_new(1);
    assert(dc_buffer_read_file(rd, path));
    assert(dc_buffer_len(rd) == 5000 && dc_buffer_ptr(rd)->tail == 0);
    for (int i = 0; i < 5000; i++) { uint8_t c; assert(dc_buffer_read(rd, &c, 1) && c == (uint8_t)(i * 31)); }
    unlink(path);
    assert(!dc_buffer_read_file(rd, "/no/existe"));

    // No-buffers
    assert(!dc_buffer_write(kv_int(1), "x", 1) && dc_buffer_ptr(KV_NULL) == NULL);

    dc_release(b); dc_release(r); dc_release(r2); dc_release(w); dc_release(rd);
}

static void circular(void) {
    KValue cb = dc_cbuffer_new(10);
    assert(dc_is_cbuffer(cb) && dc_cbuffer_empty(cb));
    assert(dc_cbuffer_len(cb) == 0 && dc_cbuffer_space(cb) == 9);   // size - 1

    // Un byte
    assert(dc_cbuffer_put(cb, 0x42, false) && dc_cbuffer_len(cb) == 1 && !dc_cbuffer_empty(cb));
    int8_t byte;
    assert(dc_cbuffer_read(cb, &byte, 1) && byte == 0x42 && dc_cbuffer_empty(cb));

    // Vuelta del anillo
    KValue c4 = dc_cbuffer_new(4);
    for (int i = 0; i < 3; i++) assert(dc_cbuffer_put(c4, (int8_t)i, false));
    assert(!dc_cbuffer_put(c4, 42, false) && dc_cbuffer_len(c4) == 3);   // lleno
    assert(dc_cbuffer_read(c4, &byte, 1) && byte == 0);
    assert(dc_cbuffer_put(c4, 42, false) && dc_cbuffer_len(c4) == 3);
    int8_t data[3];
    assert(dc_cbuffer_read(c4, data, 3) && data[0] == 1 && data[1] == 2 && data[2] == 42);

    // Escribir y espiar
    int8_t test[3] = { 7, 8, 9 }, peek[3];
    assert(dc_cbuffer_write(cb, test, 3) && dc_cbuffer_peek(cb, peek, 3));
    assert(memcmp(peek, test, 3) == 0 && dc_cbuffer_len(cb) == 3);
    assert(!dc_cbuffer_peek(cb, peek, 4));
    assert(!dc_cbuffer_write(cb, data, 7));   // no cabe: todo o nada
    assert(dc_cbuffer_len(cb) == 3);

    // Insertar al principio
    KValue c5 = dc_cbuffer_new(5);
    assert(dc_cbuffer_put(c5, 1, false) && dc_cbuffer_put(c5, 2, false) && dc_cbuffer_put(c5, 0, true));
    assert(dc_cbuffer_read(c5, data, 3) && data[0] == 0 && data[1] == 1 && data[2] == 2);

    dc_release(cb); dc_release(c4); dc_release(c5);
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("buffer");
    dc_heap_enter(h);
    linear();
    circular();
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_buffer: OK");
    return 0;
}
