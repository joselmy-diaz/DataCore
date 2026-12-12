// Fase 8: canales.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "DataCore.h"

#define PRODUCERS 4
#define PER_PRODUCER 25000   // 100 000 mensajes en total

static KValue ch;

static void* producer(void* arg) {
    int id = (int)(intptr_t)arg;
    KHeap* h = dc_heap_create("prod");
    dc_heap_enter(h);
    for (int i = 0; i < PER_PRODUCER; i++) {
        int64_t v = (int64_t)id * PER_PRODUCER + i;
        if (i % 1000 == 0) {
            // de vez en cuando un string local: el canal lo comparte
            char buf[32];
            snprintf(buf, sizeof buf, "%lld", (long long)v);
            KValue s = dc_string_new(buf);
            assert(dc_channel_send(ch, s));
            dc_release(s);
        } else {
            assert(dc_channel_send(ch, kv_int(v)));
        }
    }
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    return NULL;
}

static _Atomic int woke = 0;
static void* waiter(void* arg) {
    KValue m;
    bool got = dc_channel_recv(*(KValue*)arg, &m, -1);
    (void)got;
    atomic_store(&woke, 1);
    return NULL;
}

int main(void) {
    dc_init();
    KHeap* h = dc_heap_create("consumer");
    dc_heap_enter(h);

    // 4 productores y 1 consumidor: ninguno se pierde ni se duplica
    ch = dc_channel_new(128);
    pthread_t t[PRODUCERS];
    for (int i = 0; i < PRODUCERS; i++) pthread_create(&t[i], NULL, producer, (void*)(intptr_t)i);
    int total = PRODUCERS * PER_PRODUCER;
    char* seen = calloc((size_t)total, 1);
    for (int n = 0; n < total; n++) {
        KValue m;
        assert(dc_channel_recv(ch, &m, 5000));
        int64_t v = dc_is_string(m) ? atoll(dc_string_chars(m)) : kv_to_int64(m);
        if (dc_is_string(m)) assert(dc_is_shared(m));
        assert(v >= 0 && v < total && !seen[v]);
        seen[v] = 1;
        dc_release(m);
    }
    for (int i = 0; i < PRODUCERS; i++) pthread_join(t[i], NULL);
    for (int i = 0; i < total; i++) assert(seen[i]);
    free(seen);
    KValue extra;
    assert(!dc_channel_recv(ch, &extra, 0));   // vacío

    // El tiempo límite de recv se respeta
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    assert(!dc_channel_recv(ch, &extra, 150));
    clock_gettime(CLOCK_MONOTONIC, &b);
    double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
    printf("recv con límite de 150 ms tardó %.1f ms\n", ms);
    assert(ms >= 140 && ms < 2000);

    // close despierta al consumidor que espera
    KValue ch2 = dc_channel_new(4);
    pthread_t w;
    pthread_create(&w, NULL, waiter, &ch2);
    struct timespec pause = { 0, 50 * 1000000L };
    nanosleep(&pause, NULL);
    assert(!atomic_load(&woke));
    dc_channel_close(ch2);
    pthread_join(w, NULL);
    assert(atomic_load(&woke));
    assert(!dc_channel_send(ch2, kv_int(1)));   // cerrado: no acepta

    // Los pendientes se pueden recibir después de cerrar
    KValue ch3 = dc_channel_new(2);
    assert(dc_channel_send(ch3, kv_int(7)));
    assert(!dc_channel_try_send(ch3, kv_int(8)) || dc_channel_len(ch3) == 2);
    dc_channel_close(ch3);
    assert(dc_channel_recv(ch3, &extra, 0) && kv_to_int64(extra) == 7);

    dc_release(ch); dc_release(ch2); dc_release(ch3);
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    dc_shutdown();
    puts("test_mt_channel: OK");
    return 0;
}
