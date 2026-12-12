/**
 * @file types.c
 * @brief Registro de los tipos propios de DataCore (los llama dc_init).
 */
#include "channel.h"
#include "buffer.h"

void dc__string_destroy(void* obj, KValue self);
void dc__entry_destroy(void* obj, KValue self);
void dc__user_function_destroy(void* obj, KValue self);
void dc__numbers_init(void);
void dc__array_destroy(void* obj, KValue self);
void dc__table_destroy(void* obj, KValue self);
void dc__tree_destroy(void* obj, KValue self);

void dc__smap_destroy(void* obj, KValue self);
void dc__sarray_destroy(void* obj, KValue self);
void dc__channel_destroy(void* obj, KValue self);
void dc__buffer_destroy(void* obj, KValue self);
void dc__cbuffer_destroy(void* obj, KValue self);
KValue dc__share_buffer(KValue v, struct DcShareCtx* c);
KValue dc__share_number(KValue v, struct DcShareCtx* c);
KValue dc__share_string(KValue v, struct DcShareCtx* c);
KValue dc__share_time(KValue v, struct DcShareCtx* c);
KValue dc__share_function(KValue v, struct DcShareCtx* c);
KValue dc__share_user_function(KValue v, struct DcShareCtx* c);
KValue dc__share_entry(KValue v, struct DcShareCtx* c);
KValue dc__share_array(KValue v, struct DcShareCtx* c);
KValue dc__share_table(KValue v, struct DcShareCtx* c);
KValue dc__share_tree(KValue v, struct DcShareCtx* c);

#define REG(t, T, d, sh, name) dc_type_register((t), sizeof(T), (d), (sh), (name))

void dc__register_builtin_types(void) {
    REG(TYPE_INT64,         DcInt64,        NULL,                      dc__share_number,        "int64");
    REG(TYPE_NUMFL,         DcDouble,       NULL,                      dc__share_number,        "double");
    REG(TYPE_STRING,        DcString,       dc__string_destroy,        dc__share_string,        "string");
    REG(TYPE_ENTRY,         DcEntry,        dc__entry_destroy,         dc__share_entry,         "entry");
    REG(TYPE_TIME,          DcTime,         NULL,                      dc__share_time,          "time");
    REG(TYPE_FUNCTION,      DcFunction,     NULL,                      dc__share_function,      "function");
    REG(TYPE_USER_FUNCTION, DcUserFunction, dc__user_function_destroy, dc__share_user_function, "user_function");
    REG(TYPE_ARRAY,         DcArray,        dc__array_destroy,         dc__share_array,         "array");
    REG(TYPE_HASH_TABLE,    DcTable,        dc__table_destroy,         dc__share_table,         "table");
    REG(TYPE_AVL_TREE,      DcTree,         dc__tree_destroy,          dc__share_tree,          "tree");
    REG(TYPE_SHARED_MAP,    DcSharedMap,    dc__smap_destroy,          NULL,                    "shared_map");
    REG(TYPE_SHARED_ARRAY,  DcSharedArray,  dc__sarray_destroy,        NULL,                    "shared_array");
    REG(TYPE_CHANNEL,       DcChannel,      dc__channel_destroy,       NULL,                    "channel");
    REG(TYPE_BUFFER,        DcBuffer,       dc__buffer_destroy,        dc__share_buffer,        "buffer");
    REG(TYPE_CBUFFER,       DcCBuffer,      dc__cbuffer_destroy,       NULL,                    "cbuffer");
    dc__numbers_init();
}
