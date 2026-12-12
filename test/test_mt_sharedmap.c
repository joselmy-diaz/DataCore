// Fase 7: N lectores leen root mientras un escritor inserta y reemplaza.
// Los lectores siempre ven un valor completo, el viejo o el nuevo.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "DataCore.h"

#define READERS 4
#define WRITES 20000
#define LEN 64

static _Atomic int stop = 0;
static _Atomic long reads = 0;

static void* reader(void* arg) {
    KValue root = dc_root();
    while (!atomic_load(&stop)) {
        KValue v = dc_smap_get(root, "valor");
        if (!kv_is_null(v)) {
            const char* s = dc_string_chars(v);
            assert(strlen(s) == LEN);
            for (int i = 1; i < LEN; i++) assert(s[i] == s[0]);   // nunca a medias
            dc_release(v);
            atomic_fetch_add(&reads, 1);
        }
        KValue n = dc_smap_get(root, "contador");
        dc_release(n);
    }
    return NULL;
}

static void* writer(void* arg) {
    KHeap* h = dc_heap_create("writer");
    dc_heap_enter(h);
    KValue root = dc_root();
    char buf[LEN + 1];
    for (int i = 0; i < WRITES; i++) {
        memset(buf, 'a' + i % 26, LEN);
        buf[LEN] = 0;
        KValue s = dc_string_new(buf);      // local: dc_smap_put lo comparte
        assert(dc_smap_put(root, "valor", s));
        dc_release(s);
        dc_smap_put(root, "contador", kv_int(i));
        char k[32];
        snprintf(k, sizeof k, "k%d", i % 500);   // inserciones y reemplazos
        dc_smap_put(root, k, kv_int(i));
    }
    assert(dc_heap_live(h) == 0);
    dc_heap_destroy(h);
    return NULL;
}

int main(void) {
    dc_init();
    dc_root();
    pthread_t r[READERS], w;
    for (int i = 0; i < READERS; i++) pthread_create(&r[i], NULL, reader, NULL);
    pthread_create(&w, NULL, writer, NULL);
    pthread_join(w, NULL);
    atomic_store(&stop, 1);
    for (int i = 0; i < READERS; i++) pthread_join(r[i], NULL);
    assert(dc_smap_count(dc_root()) == 502);
    printf("lecturas completas: %ld\n", atomic_load(&reads));
    dc_shutdown();
    puts("test_mt_sharedmap: OK");
    return 0;
}
