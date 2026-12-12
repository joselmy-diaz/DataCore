// Fase 7: acceder al objeto local de otra VM aborta en Debug (en un proceso
// hijo con fork).
#include <assert.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include "DataCore.h"

static KValue foreign;

static void* other_vm(void* arg) {
    KHeap* h = dc_heap_create("vm-B");
    dc_heap_enter(h);
    (void)dc_string_chars(foreign);   // debe abortar
    return NULL;
}

int main(void) {
#ifdef NDEBUG
    puts("test_mt_owner: omitido (sin comprobaciones de dueño en Release)");
    return 0;
#else
    dc_init();
    KHeap* a = dc_heap_create("vm-A");
    dc_heap_enter(a);
    foreign = dc_string_new("de A");
    assert(dc_string_len(foreign) == 4);   // el dueño sí puede

    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        pthread_t t;
        pthread_create(&t, NULL, other_vm, NULL);
        pthread_join(t, NULL);
        _exit(0);   // no debería llegar
    }
    int status = 0;
    waitpid(pid, &status, 0);
    assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);

    // Lo compartido sí se puede leer desde otra VM
    KValue pub = dc_share(foreign);
    foreign = pub;
    pid = fork();
    if (pid == 0) {
        pthread_t t;
        pthread_create(&t, NULL, other_vm, NULL);
        pthread_join(t, NULL);
        _exit(0);
    }
    waitpid(pid, &status, 0);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    puts("test_mt_owner: OK");
    return 0;
#endif
}
