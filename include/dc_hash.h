#ifndef DATACORE_HASH_H
#define DATACORE_HASH_H
#include <stddef.h>
#include <stdint.h>

/** Única función hash de strings de DataCore (FNV-1a de 64 bits). */
uint64_t dc_hash(const char* key);
uint64_t dc_hash_bytes(const void* data, size_t len);

#endif
