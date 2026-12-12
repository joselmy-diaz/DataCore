// Fase 1: comprueba que un ejecutable enlaza DataCore y que dc_hash existe.
#include <assert.h>
#include <stdio.h>
#include "DataCore.h"

int main(void) {
    assert(dc_hash("") == dc_hash(""));
    assert(dc_hash("abc") != dc_hash("abd"));
    assert(dc_hash_bytes("abc", 3) == dc_hash("abc"));
    puts("test_link: OK");
    return 0;
}
