/**
 * @file values.c
 * @brief Strings, entradas, tiempo y funciones.
 */
#include <stdlib.h>
#include <string.h>
#include "obj.h"
#include "dc_hash.h"
#include "logging.h"

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------

void dc__string_destroy(void* obj, KValue self) {
    DcString* s = obj;
    free(s->chars);
    s->chars = NULL;
}

bool dc_is_string(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_STRING; }

KValue dc_string_new_len(const char* str, size_t len) {
    dc_init();
    DcString* s;
    KValue v = arena_alloc(TYPE_STRING, (void**)&s);
    if (!s) return KV_NULL;
    atomic_init(&s->obj.type, TYPE_STRING);
    s->chars = malloc(len + 1);
    if (!s->chars) { dc_release(v); return KV_NULL; }
    if (str && len) memcpy(s->chars, str, len);
    s->chars[len] = '\0';
    s->length = len;
    s->capacity = len + 1;
    return v;
}

KValue dc_string_new(const char* str) { return dc_string_new_len(str, str ? strlen(str) : 0); }

const char* dc_string_chars(KValue v) {
    if (!dc_is_string(v)) return "";
    DcString* s = arena_get(v);
    return (s && s->chars) ? s->chars : "";
}

size_t dc_string_len(KValue v) {
    if (!dc_is_string(v)) return 0;
    DcString* s = arena_get(v);
    return s ? s->length : 0;
}

static bool reserve(DcString* s, size_t need) {
    if (need <= s->capacity) return true;
    size_t cap = s->capacity ? s->capacity : 16;
    while (cap < need) cap *= 2;
    char* n = realloc(s->chars, cap);
    if (!n) return false;
    s->chars = n;
    s->capacity = cap;
    return true;
}

static DcString* writable_string(KValue v, const char* fn) {
    if (!dc_is_string(v)) return NULL;
    uint32_t flags = dc_slot_flags(v);
    if (flags & (SLOT_FROZEN | SLOT_SHARED)) {
        LOG_ERROR("%s: el string está congelado o es compartido", fn);
        return NULL;
    }
    return arena_get(v);
}

bool dc_string_set(KValue v, const char* str) {
    DcString* s = writable_string(v, "dc_string_set");
    if (!s || !str) return false;
    size_t len = strlen(str);
    // Si str apunta dentro del propio string, copiar antes de redimensionar
    char* tmp = NULL;
    if (s->chars && str >= s->chars && str < s->chars + s->capacity) {
        tmp = strdup(str);
        if (!tmp) return false;
        str = tmp;
    }
    bool ok = reserve(s, len + 1);
    if (ok) {
        memcpy(s->chars, str, len + 1);
        s->length = len;
        // encoger si sobra mucho
        if (s->capacity > 64 && s->capacity > 4 * (len + 1)) {
            char* n = realloc(s->chars, len + 1);
            if (n) { s->chars = n; s->capacity = len + 1; }
        }
    }
    free(tmp);
    return ok;
}

bool dc_string_append(KValue v, const char* str, size_t len) {
    DcString* s = writable_string(v, "dc_string_append");
    if (!s || (!str && len)) return false;
    if (!reserve(s, s->length + len + 1)) return false;
    memmove(s->chars + s->length, str, len);
    s->length += len;
    s->chars[s->length] = '\0';
    return true;
}

KValue dc_string_concat(KValue a, KValue b) {
    size_t la = dc_string_len(a), lb = dc_string_len(b);
    KValue v = dc_string_new_len(NULL, la + lb);
    DcString* s = arena_get(v);
    if (!s) return KV_NULL;
    memcpy(s->chars, dc_string_chars(a), la);
    memcpy(s->chars + la, dc_string_chars(b), lb);
    s->chars[la + lb] = '\0';
    return v;
}

bool dc_obj_eq(KValue a, KValue b) {
    if (kv_same(a, b)) return true;
    if (dc_is_string(a) && dc_is_string(b)) {
        size_t la = dc_string_len(a);
        return la == dc_string_len(b) && memcmp(dc_string_chars(a), dc_string_chars(b), la) == 0;
    }
    return false;
}

uint64_t dc_obj_hash(KValue v) {
    if (dc_is_string(v)) return dc_hash_bytes(dc_string_chars(v), dc_string_len(v));
    return kv__mix64(((uint64_t)kv_handle_type(v) << 40) ^ ((uint64_t)kv_handle_gen(v) << 28)
                     ^ kv_handle_index(v) ^ (kv_handle_shared(v) ? (1ull << 39) : 0));
}

// ---------------------------------------------------------------------------
// Entradas
// ---------------------------------------------------------------------------

void dc__entry_destroy(void* obj, KValue self) {
    DcEntry* e = obj;
    free(e->key);
    e->key = NULL;
    KValue val = e->value;
    e->value = KV_NULL;
    dc_release(val);
}

KValue dc_entry_new(const char* key, KValue value) {
    dc_init();
    DcEntry* e;
    KValue v = arena_alloc(TYPE_ENTRY, (void**)&e);
    if (!e) return KV_NULL;
    atomic_init(&e->obj.type, TYPE_ENTRY);
    e->key = strdup(key ? key : "");
    if (!e->key) { dc_release(v); return KV_NULL; }
    e->hash = dc_hash(e->key);
    e->height = 1;
    dc_retain(value);
    e->value = value;
    return v;
}

const char* dc_entry_key(KValue entry) {
    if (!kv_is_handle(entry) || kv_handle_type(entry) != TYPE_ENTRY) return NULL;
    DcEntry* e = arena_get(entry);
    return e ? e->key : NULL;
}

KValue dc_entry_value(KValue entry) {
    if (!kv_is_handle(entry) || kv_handle_type(entry) != TYPE_ENTRY) return KV_NULL;
    DcEntry* e = arena_get(entry);
    return e ? e->value : KV_NULL;
}

void dc_entry_set_value(KValue entry, KValue value) {
    if (!kv_is_handle(entry) || kv_handle_type(entry) != TYPE_ENTRY) return;
    if (dc_slot_flags(entry) & SLOT_FROZEN) {
        LOG_ERROR("dc_entry_set_value: la entrada está congelada");
        return;
    }
    DcEntry* e = arena_get(entry);
    if (!e) return;
    dc_retain(value);
    KValue old = e->value;
    e->value = value;
    dc_release(old);
}

// ---------------------------------------------------------------------------
// Tiempo
// ---------------------------------------------------------------------------

KValue dc_time_new(void) {
    dc_init();
    DcTime* t;
    KValue v = arena_alloc(TYPE_TIME, (void**)&t);
    if (!t) return KV_NULL;
    atomic_init(&t->obj.type, TYPE_TIME);
    clock_gettime(CLOCK_REALTIME, &t->ts);
    return v;
}

bool dc_time_get(KValue v, struct timespec* out) {
    if (!kv_is_handle(v) || kv_handle_type(v) != TYPE_TIME) return false;
    DcTime* t = arena_get(v);
    if (!t) return false;
    if (out) *out = t->ts;
    return true;
}

double dc_time_seconds(KValue v) {
    struct timespec ts;
    if (!dc_time_get(v, &ts)) return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

void dc_time_set_future(KValue v, int64_t seconds, int64_t nanos) {
    if (!kv_is_handle(v) || kv_handle_type(v) != TYPE_TIME) return;
    if (dc_slot_flags(v) & SLOT_FROZEN) return;
    DcTime* t = arena_get(v);
    if (!t) return;
    clock_gettime(CLOCK_REALTIME, &t->ts);
    // Normalizar: los nanosegundos pueden pasar de un segundo (o ser negativos)
    int64_t extra = nanos / 1000000000LL;
    int64_t rem = nanos % 1000000000LL;
    int64_t sec = (int64_t)t->ts.tv_sec + seconds + extra;
    int64_t nsec = (int64_t)t->ts.tv_nsec + rem;
    while (nsec >= 1000000000LL) { nsec -= 1000000000LL; sec++; }
    while (nsec < 0) { nsec += 1000000000LL; sec--; }
    t->ts.tv_sec = (time_t)sec;
    t->ts.tv_nsec = (long)nsec;
}

// ---------------------------------------------------------------------------
// Funciones
// ---------------------------------------------------------------------------

static KValue function_new(void* fn, uint8_t abi) {
    dc_init();
    DcFunction* f;
    KValue v = arena_alloc(TYPE_FUNCTION, (void**)&f);
    if (!f) return KV_NULL;
    atomic_init(&f->obj.type, TYPE_FUNCTION);
    f->fn = fn;
    f->abi = abi;
    return v;
}

KValue dc_function_new(DcFun fn) { return function_new((void*)fn, DC_FUN_ABI_KVALUE); }

DcFun dc_function_get(KValue v) {
    if (!kv_is_handle(v) || kv_handle_type(v) != TYPE_FUNCTION) return NULL;
    DcFunction* f = arena_get(v);
    return (f && f->abi == DC_FUN_ABI_KVALUE) ? (DcFun)f->fn : NULL;
}

void dc__user_function_destroy(void* obj, KValue self) {
    DcUserFunction* f = obj;
    if (f->param_names) {
        for (int i = 0; i < f->param_count; i++) free(f->param_names[i]);
        free(f->param_names);
        f->param_names = NULL;
    }
}

KValue dc_user_function_new(size_t offset, int param_count, const char* const* names) {
    dc_init();
    DcUserFunction* f;
    KValue v = arena_alloc(TYPE_USER_FUNCTION, (void**)&f);
    if (!f) return KV_NULL;
    atomic_init(&f->obj.type, TYPE_USER_FUNCTION);
    f->bytecode_offset = offset;
    f->param_count = 0;
    if (param_count > 0 && names) {
        f->param_names = calloc((size_t)param_count, sizeof(char*));
        if (f->param_names) {
            for (int i = 0; i < param_count; i++) f->param_names[i] = strdup(names[i] ? names[i] : "");
            f->param_count = param_count;
        }
    }
    return v;
}

// ---------------------------------------------------------------------------

const char* dc_kind_name(KValue v) {
    switch (kv_type(v)) {
        case TYPE_NULL:          return "null";
        case TYPE_BOOL_F:
        case TYPE_BOOL_T:        return "bool";
        case TYPE_NUM:
        case TYPE_NUMFL:         return "number";
        case TYPE_STRING:        return "string";
        case TYPE_ENTRY:         return "entry";
        case TYPE_TIME:          return "time";
        case TYPE_ARRAY:         return "array";
        case TYPE_AVL_TREE:      return "tree";
        case TYPE_HASH_TABLE:    return "table";
        case TYPE_FUNCTION:      return "function";
        case TYPE_USER_FUNCTION: return "user_function";
        case TYPE_BUFFER:        return "buffer";
        case TYPE_CBUFFER:       return "cbuffer";
        case TYPE_SHARED_MAP:    return "shared_map";
        case TYPE_SHARED_ARRAY:  return "shared_array";
        case TYPE_CHANNEL:       return "channel";
        default:                 return dc_type_name(kv_type(v));
    }
}
