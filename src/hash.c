#include "dc_hash.h"

uint64_t dc_hash_bytes(const void* data, size_t len) {
    const unsigned char* p = data;
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

uint64_t dc_hash(const char* key) {
    uint64_t h = 1469598103934665603ull;
    if (!key) return h;
    for (const unsigned char* p = (const unsigned char*)key; *p; p++) {
        h ^= *p;
        h *= 1099511628211ull;
    }
    return h;
}
