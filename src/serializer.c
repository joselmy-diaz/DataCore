/**
 * @file serializer.c
 * @brief Serialización binaria (plan fase 10). Corrige el serializador viejo:
 * tipo leído del valor (no del ID), varints de 64 bits con zigzag, double de
 * 8 bytes, longitudes en varint, cada lectura comprobada y una tabla de
 * serializadores estática inicializada con pthread_once.
 */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "serializer.h"
#include "logging.h"

typedef struct { DcSerializeFn ser; DcDeserializeFn deser; } SerEntry;
static SerEntry g_table[256];
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_reg_lock = PTHREAD_MUTEX_INITIALIZER;

static bool deserialize_typed(DcBuffer* b, int8_t type, KValue* out, int depth);

// ---------------------------------------------------------------------------
// Primitivas
// ---------------------------------------------------------------------------

bool dc_write_varint(DcBuffer* b, uint64_t v) {
    uint8_t tmp[10];
    int n = 0;
    while (v >= 0x80) { tmp[n++] = (uint8_t)(v | 0x80); v >>= 7; }
    tmp[n++] = (uint8_t)v;
    return dcb_write(b, tmp, (size_t)n);
}

bool dc_read_varint(DcBuffer* b, uint64_t* out) {
    uint64_t v = 0;
    for (int shift = 0; shift < 70; shift += 7) {
        uint8_t byte;
        if (!dcb_read(b, &byte, 1)) return false;        // truncado
        if (shift == 63 && (byte & 0x7E)) return false;  // desborda 64 bits
        v |= (uint64_t)(byte & 0x7F) << shift;
        if (!(byte & 0x80)) { *out = v; return true; }
    }
    return false;                                        // demasiados bytes
}

static bool write_bytes(DcBuffer* b, const void* p, size_t n) {
    return dc_write_varint(b, n) && dcb_write(b, p, n);
}

// Lee una longitud y comprueba que esos bytes existen antes de reservar nada.
static bool read_len(DcBuffer* b, size_t* n) {
    uint64_t v;
    if (!dc_read_varint(b, &v)) return false;
    if (v > (uint64_t)(b->head - b->tail)) return false;
    *n = (size_t)v;
    return true;
}

static bool read_key(DcBuffer* b, char** key) {
    size_t n;
    if (!read_len(b, &n)) return false;
    char* k = malloc(n + 1);
    if (!k) return false;
    if (!dcb_read(b, k, n)) { free(k); return false; }
    if (memchr(k, 0, n)) { free(k); return false; }      // las claves son strings C
    k[n] = 0;
    *key = k;
    return true;
}

// ---------------------------------------------------------------------------
// Serializadores de DataCore
// ---------------------------------------------------------------------------

typedef struct { DcBuffer* buf; int depth; bool ok; } WriteCtx;
static bool write_pair(const char* key, KValue value, void* ud) {
    WriteCtx* w = ud;
    w->ok = write_bytes(w->buf, key, strlen(key)) && dc_serialize_child(w->buf, value, w->depth);
    return w->ok;
}

static bool ser_dict(DcBuffer* b, KValue v, int depth) {
    if (!dc_write_varint(b, dc_dict_count(v))) return false;
    WriteCtx w = { b, depth + 1, true };
    dc_dict_foreach(v, write_pair, &w);
    return w.ok;
}

static bool deser_dict(DcBuffer* b, KValue* out, int depth, bool tree) {
    uint64_t n;
    if (!dc_read_varint(b, &n)) return false;
    if (n > (uint64_t)(b->head - b->tail)) return false;   // cada par ocupa ≥ 2 bytes
    KValue d = tree ? dc_tree_new() : dc_table_new(n < 8 ? 8 : (size_t)n);
    if (kv_is_null(d)) return false;
    for (uint64_t i = 0; i < n; i++) {
        char* key;
        KValue val;
        if (!read_key(b, &key)) { dc_release(d); return false; }
        if (!dc_deserialize_child(b, &val, depth + 1)) { free(key); dc_release(d); return false; }
        bool ok = dc_dict_put(d, key, val);
        free(key);
        dc_release(val);
        if (!ok) { dc_release(d); return false; }
    }
    *out = d;
    return true;
}

static bool ser_tree(DcBuffer* b, KValue v, int d)  { return ser_dict(b, v, d); }
static bool deser_tree(DcBuffer* b, KValue* o, int d)  { return deser_dict(b, o, d, true); }
static bool deser_table(DcBuffer* b, KValue* o, int d) { return deser_dict(b, o, d, false); }

static bool ser_string(DcBuffer* b, KValue v, int d) {
    return write_bytes(b, dc_string_chars(v), dc_string_len(v));
}

static bool deser_string(DcBuffer* b, KValue* out, int d) {
    size_t n;
    if (!read_len(b, &n)) return false;
    KValue s = dc_string_new_len(NULL, n);
    DcString* sp = arena_get(s);
    if (!sp) return false;
    if (!dcb_read(b, sp->chars, n)) { dc_release(s); return false; }
    sp->chars[n] = 0;
    *out = s;
    return true;
}

static bool ser_entry(DcBuffer* b, KValue v, int d) {
    const char* k = dc_entry_key(v);
    return write_bytes(b, k, strlen(k)) && dc_serialize_child(b, dc_entry_value(v), d + 1);
}

static bool deser_entry(DcBuffer* b, KValue* out, int d) {
    char* key;
    KValue val;
    if (!read_key(b, &key)) return false;
    if (!dc_deserialize_child(b, &val, d + 1)) { free(key); return false; }
    *out = dc_entry_new(key, val);
    free(key);
    dc_release(val);
    return !kv_is_null(*out);
}

static bool ser_array(DcBuffer* b, KValue v, int d) {
    uint32_t n = dc_array_len(v);
    if (!dc_write_varint(b, n)) return false;
    for (uint32_t i = 0; i < n; i++)
        if (!dc_serialize_child(b, dc_array_get(v, i), d + 1)) return false;
    return true;
}

static bool deser_array(DcBuffer* b, KValue* out, int d) {
    uint64_t n;
    if (!dc_read_varint(b, &n)) return false;
    if (n > (uint64_t)(b->head - b->tail)) return false;   // cada elemento ≥ 1 byte
    KValue a = dc_array_new((size_t)n);
    if (kv_is_null(a)) return false;
    for (uint64_t i = 0; i < n; i++) {
        KValue x;
        if (!dc_deserialize_child(b, &x, d + 1)) { dc_release(a); return false; }
        dc_array_push(a, x);
        dc_release(x);
    }
    *out = a;
    return true;
}

static bool ser_time(DcBuffer* b, KValue v, int d) {
    struct timespec ts;
    if (!dc_time_get(v, &ts)) return false;
    return dc_write_varint(b, dc_zigzag((int64_t)ts.tv_sec)) && dc_write_varint(b, (uint64_t)ts.tv_nsec);
}

static bool deser_time(DcBuffer* b, KValue* out, int d) {
    uint64_t s, ns;
    if (!dc_read_varint(b, &s) || !dc_read_varint(b, &ns) || ns >= 1000000000ull) return false;
    KValue t = dc_time_new();
    DcTime* tp = arena_get(t);
    if (!tp) return false;
    tp->ts.tv_sec = (time_t)dc_unzigzag(s);
    tp->ts.tv_nsec = (long)ns;
    *out = t;
    return true;
}

static bool ser_buffer(DcBuffer* b, KValue v, int d) {
    DcBuffer* src = arena_get(v);
    if (!src || src == b) return false;
    return write_bytes(b, src->buffer + src->tail, src->head - src->tail);
}

static bool deser_buffer(DcBuffer* b, KValue* out, int d) {
    size_t n;
    if (!read_len(b, &n)) return false;
    KValue nb = dc_buffer_new(n);
    DcBuffer* p = dc_buffer_ptr(nb);
    if (!p) return false;
    if (!dcb_read(b, p->buffer, n)) { dc_release(nb); return false; }
    p->head = n;
    *out = nb;
    return true;
}

static void init_table(void) {
    g_table[TYPE_STRING]     = (SerEntry){ ser_string, deser_string };
    g_table[TYPE_ENTRY]      = (SerEntry){ ser_entry,  deser_entry };
    g_table[TYPE_ARRAY]      = (SerEntry){ ser_array,  deser_array };
    g_table[TYPE_AVL_TREE]   = (SerEntry){ ser_tree,   deser_tree };
    g_table[TYPE_HASH_TABLE] = (SerEntry){ ser_dict,   deser_table };
    g_table[TYPE_SHARED_MAP] = (SerEntry){ ser_dict,   NULL };      // se lee como tabla
    g_table[TYPE_TIME]       = (SerEntry){ ser_time,   deser_time };
    g_table[TYPE_BUFFER]     = (SerEntry){ ser_buffer, deser_buffer };
}

bool dc_serializer_register(uint8_t type, DcSerializeFn ser, DcDeserializeFn deser) {
    pthread_once(&g_once, init_table);
    if (type <= DC_TYPE_DATACORE_LAST) return false;   // los de DataCore son fijos
    pthread_mutex_lock(&g_reg_lock);
    g_table[type] = (SerEntry){ ser, deser };
    pthread_mutex_unlock(&g_reg_lock);
    return true;
}

// ---------------------------------------------------------------------------
// Entrada
// ---------------------------------------------------------------------------

bool dc_serialize_child(DcBuffer* b, KValue v, int depth) {
    if (!b || depth > DC_SERIAL_MAX_DEPTH) return false;
    pthread_once(&g_once, init_table);
    uint8_t t = kv_type(v);
    int8_t wire = (int8_t)t;
    if (t == TYPE_SHARED_MAP) wire = TYPE_HASH_TABLE;
    switch (t) {
        case TYPE_NULL: case TYPE_BOOL_F: case TYPE_BOOL_T:
            return dcb_write(b, &wire, 1);
        case TYPE_NUM:
            return dcb_write(b, &wire, 1) && dc_write_varint(b, dc_zigzag(kv_to_int64(v)));
        case TYPE_NUMFL: {
            double d = kv_to_number(v);
            uint8_t le[8];
            uint64_t u; memcpy(&u, &d, 8);
            for (int i = 0; i < 8; i++) le[i] = (uint8_t)(u >> (8 * i));
            return dcb_write(b, &wire, 1) && dcb_write(b, le, 8);
        }
        default: {
            SerEntry e = g_table[t];
            if (!e.ser) {
                LOG_ERROR("dc_serialize: el tipo %s (%u) no se puede serializar", dc_kind_name(v), t);
                return false;
            }
            return dcb_write(b, &wire, 1) && e.ser(b, v, depth);
        }
    }
}

bool dc_deserialize_child(DcBuffer* b, KValue* out, int depth) {
    int8_t type;
    if (!b || !dcb_read(b, &type, 1)) return false;
    return depth <= DC_SERIAL_MAX_DEPTH && deserialize_typed(b, type, out, depth);
}

static bool deserialize_typed(DcBuffer* b, int8_t type, KValue* out, int depth) {
    *out = KV_NULL;
    if (!b || depth > DC_SERIAL_MAX_DEPTH) return false;
    pthread_once(&g_once, init_table);
    uint8_t t = (uint8_t)type;
    switch (t) {
        case TYPE_NULL:   *out = KV_NULL;  return true;
        case TYPE_BOOL_F: *out = KV_FALSE; return true;
        case TYPE_BOOL_T: *out = KV_TRUE;  return true;
        case TYPE_NUM: {
            uint64_t z;
            if (!dc_read_varint(b, &z)) return false;
            *out = kv_int(dc_unzigzag(z));
            return true;
        }
        case TYPE_NUMFL: {
            uint8_t le[8];
            if (!dcb_read(b, le, 8)) return false;
            uint64_t u = 0;
            for (int i = 0; i < 8; i++) u |= (uint64_t)le[i] << (8 * i);
            double d; memcpy(&d, &u, 8);
            *out = kv_double(d);
            return true;
        }
        default: {
            SerEntry e = g_table[t];
            if (!e.deser) {
                LOG_ERROR("dc_deserialize: tipo desconocido %u", t);
                return false;
            }
            return e.deser(b, out, depth);
        }
    }
}

bool dc_serialize(DcBuffer* b, KValue v)                   { return dc_serialize_child(b, v, 0); }
bool dc_deserialize(DcBuffer* b, int8_t type, KValue* out) { return deserialize_typed(b, type, out, 0); }
bool dc_deserialize_any(DcBuffer* b, KValue* out)          { return dc_deserialize_child(b, out, 0); }
