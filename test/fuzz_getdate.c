// Fuzz opcional de dc_deserialize (libFuzzer): cmake -DDC_FUZZ=ON con clang.
#include <stddef.h>
#include <stdint.h>
#include "DataCore.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static KHeap* heap;
    if (!heap) { log_set_level(LOG_LEVEL_NONE); dc_init(); heap = dc_heap_create("fuzz"); dc_heap_enter(heap); }
    KValue b = dc_buffer_new(size + 1);
    dc_buffer_write(b, data, size);
    KValue out;
    if (dc_deserialize_any(dc_buffer_ptr(b), &out)) {
        // y lo que se leyó se vuelve a escribir sin fallar
        KValue b2 = dc_buffer_new(size + 16);
        dc_serialize(dc_buffer_ptr(b2), out);
        dc_release(b2);
        dc_release(out);
    }
    dc_release(b);
    return 0;
}
