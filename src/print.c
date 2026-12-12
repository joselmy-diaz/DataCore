/**
 * @file print.c
 * @brief Impresión de valores (plan fase 11).
 */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "print.h"
#include "DataCore.h"

#define C_RED     "\x1b[31m"
#define C_GREEN   "\x1b[32m"
#define C_YELLOW  "\x1b[33m"
#define C_BLUE    "\x1b[34m"
#define C_MAGENTA "\x1b[35m"
#define C_CYAN    "\x1b[36m"
#define C_GRAY    "\x1b[38;2;176;174;174m"
#define C_RESET   "\x1b[0m"
#define MAX_DEPTH 32

static _Atomic int g_color_mode = -1;
void dc_print_set_colors(int mode) { atomic_store(&g_color_mode, mode); }

typedef struct { FILE* out; bool color; } P;

static void col(P* p, const char* c) { if (p->color) fputs(c, p->out); }

static void print_value(P* p, KValue v, int depth);

typedef struct { P* p; int depth; bool first; } DictCtx;
static bool dict_cb(const char* key, KValue value, void* ud) {
    DictCtx* c = ud;
    if (!c->first) fputs(", ", c->p->out);
    c->first = false;
    fprintf(c->p->out, "%s: ", key);
    print_value(c->p, value, c->depth + 1);
    return true;
}

static void print_value(P* p, KValue v, int depth) {
    FILE* o = p->out;
    if (depth > MAX_DEPTH) { fputs("…", o); return; }
    if (kv_is_handle(v) && !dc_slot_flags(v)) {
        fprintf(o, "<handle liberado tipo=%u índice=%u gen=%u>", kv_handle_type(v),
                kv_handle_index(v), kv_handle_gen(v));
        return;
    }
    switch (kv_type(v)) {
        case TYPE_NULL:   col(p, C_RED);     fputs("null", o);  col(p, C_RESET); return;
        case TYPE_BOOL_F: col(p, C_MAGENTA); fputs("false", o); col(p, C_RESET); return;
        case TYPE_BOOL_T: col(p, C_MAGENTA); fputs("true", o);  col(p, C_RESET); return;
        case TYPE_NUM:    fprintf(o, "%lld", (long long)kv_to_int64(v)); return;
        case TYPE_NUMFL:  fprintf(o, "%g", kv_to_number(v)); return;
        case TYPE_STRING:
            col(p, C_YELLOW);
            fwrite(dc_string_chars(v), 1, dc_string_len(v), o);
            col(p, C_RESET);
            return;
        case TYPE_ENTRY:
            fprintf(o, "%s: ", dc_entry_key(v));
            print_value(p, dc_entry_value(v), depth + 1);
            return;
        case TYPE_TIME: {
            struct timespec ts = {0};
            dc_time_get(v, &ts);
            col(p, C_CYAN);
            fprintf(o, "Time(sec: %lld, nsec: %ld)", (long long)ts.tv_sec, ts.tv_nsec);
            col(p, C_RESET);
            return;
        }
        case TYPE_ARRAY: {
            fputc('[', o);
            uint32_t n = dc_array_len(v);
            for (uint32_t i = 0; i < n; i++) {
                if (i) fputs(", ", o);
                print_value(p, dc_array_get(v, i), depth + 1);
            }
            fputc(']', o);
            return;
        }
        case TYPE_SHARED_ARRAY: {
            fputc('[', o);
            uint32_t n = dc_sarray_len(v);
            for (uint32_t i = 0; i < n; i++) {
                if (i) fputs(", ", o);
                KValue x = dc_sarray_get(v, i);
                print_value(p, x, depth + 1);
                dc_release(x);
            }
            fputc(']', o);
            return;
        }
        case TYPE_HASH_TABLE:
        case TYPE_AVL_TREE:
        case TYPE_SHARED_MAP: {
            fputc('{', o);
            DictCtx c = { p, depth, true };
            dc_dict_foreach(v, dict_cb, &c);
            fputc('}', o);
            return;
        }
        case TYPE_FUNCTION:
            col(p, C_GREEN); fputs("<Function Object>", o); col(p, C_RESET); return;
        case TYPE_USER_FUNCTION: {
            DcUserFunction* f = arena_get(v);
            col(p, C_GREEN);
            fprintf(o, "<UserFunction @%zu>", f ? f->bytecode_offset : (size_t)0);
            col(p, C_RESET);
            return;
        }
        case TYPE_BUFFER:  fprintf(o, "<Buffer %zu bytes>", dc_buffer_len(v)); return;
        case TYPE_CBUFFER: fprintf(o, "<CBuffer %zu bytes>", dc_cbuffer_len(v)); return;
        case TYPE_CHANNEL: fprintf(o, "<Channel %u>", dc_channel_len(v)); return;
        default:
            col(p, C_GRAY);
            fprintf(o, "<%s>", dc_type_name(kv_type(v)));
            col(p, C_RESET);
            return;
    }
}

static bool want_color(FILE* out) {
    int m = atomic_load(&g_color_mode);
    if (m >= 0) return m != 0;
    return isatty(fileno(out));
}

void dc_fprint(FILE* out, KValue v) {
    if (!out) out = stdout;
    P p = { out, want_color(out) };
    print_value(&p, v, 0);
}

void dc_fprintln(FILE* out, KValue v) {
    if (!out) out = stdout;
    dc_fprint(out, v);
    fputc('\n', out);
}

void dc_printf(KValue v) { dc_fprint(stdout, v); }
void dc_print(KValue v)  { dc_fprintln(stdout, v); }

char* dc_to_cstring(KValue v) {
    char* buf = NULL;
    size_t len = 0;
    FILE* f = open_memstream(&buf, &len);
    if (!f) return NULL;
    P p = { f, false };
    print_value(&p, v, 0);
    fclose(f);
    return buf;
}
