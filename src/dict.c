/**
 * @file dict.c
 * @brief insertD/searchD genéricos: despachan según el tipo (tabla, árbol o
 * SharedMap).
 */
#include "structure.h"
#include "shared.h"

bool dc_is_dict(KValue v) {
    if (!kv_is_handle(v)) return false;
    uint8_t t = kv_handle_type(v);
    return t == TYPE_HASH_TABLE || t == TYPE_AVL_TREE || t == TYPE_SHARED_MAP;
}

bool dc_dict_insert(KValue d, KValue entry) {
    if (!kv_is_handle(d)) { dc_release(entry); return false; }
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: return dc_table_insert(d, entry);
        case TYPE_AVL_TREE:   return dc_tree_insert(d, entry);
        case TYPE_SHARED_MAP: {
            bool ok = dc_smap_put(d, dc_entry_key(entry), dc_entry_value(entry));
            dc_release(entry);
            return ok;
        }
        default:
            dc_release(entry);
            return false;
    }
}

bool dc_dict_put(KValue d, const char* key, KValue value) {
    if (kv_is_handle(d) && kv_handle_type(d) == TYPE_SHARED_MAP) return dc_smap_put(d, key, value);
    KValue e = dc_entry_new(key, value);
    if (kv_is_null(e)) return false;
    return dc_dict_insert(d, e);
}

KValue dc_dict_get(KValue d, const char* key) {
    if (!kv_is_handle(d)) return KV_NULL;
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: return dc_table_get(d, key);
        case TYPE_AVL_TREE:   return dc_tree_get(d, key);
        case TYPE_SHARED_MAP: return dc_smap_peek(d, key);
        default:              return KV_NULL;
    }
}

bool dc_dict_has(KValue d, const char* key) {
    if (!kv_is_handle(d)) return false;
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: return dc_table_has(d, key);
        case TYPE_AVL_TREE:   return dc_tree_has(d, key);
        case TYPE_SHARED_MAP: return dc_smap_has(d, key);
        default:              return false;
    }
}

uint32_t dc_dict_count(KValue d) {
    if (!kv_is_handle(d)) return 0;
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: return dc_table_count(d);
        case TYPE_AVL_TREE:   return dc_tree_size(d);
        case TYPE_SHARED_MAP: return dc_smap_count(d);
        default:              return 0;
    }
}

KValue* dc_table_cell(KValue t, const char* key);
KValue* dc_tree_cell(KValue t, const char* key);
uint32_t dc_table_epoch(KValue t);
uint32_t dc_tree_epoch(KValue t);

KValue* dc_dict_cell(KValue d, const char* key) {
    if (!kv_is_handle(d)) return NULL;
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: return dc_table_cell(d, key);
        case TYPE_AVL_TREE:   return dc_tree_cell(d, key);
        default:              return NULL;   // SharedMap: sus valores no se prestan así
    }
}

uint32_t dc_dict_epoch(KValue d) {
    if (!kv_is_handle(d)) return 0;
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: return dc_table_epoch(d);
        case TYPE_AVL_TREE:   return dc_tree_epoch(d);
        default:              return 0;
    }
}

void dc_dict_foreach(KValue d, DcEntryVisitor fn, void* ud) {
    if (!kv_is_handle(d)) return;
    switch (kv_handle_type(d)) {
        case TYPE_HASH_TABLE: dc_table_foreach(d, fn, ud); break;
        case TYPE_AVL_TREE:   dc_tree_foreach(d, fn, ud); break;
        case TYPE_SHARED_MAP: dc_smap_foreach(d, fn, ud); break;
        default: break;
    }
}
