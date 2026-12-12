/**
 * @file tree.c
 * @brief Árbol AVL ordenado por clave con strcmp (plan fase 6). Corrige el
 * árbol viejo, que ordenaba por hash(key) y confundía claves con el mismo
 * hash, y que sumaba size al reemplazar.
 */
#include <stdlib.h>
#include <string.h>
#include "structure.h"
#include "logging.h"

bool dc_is_tree(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_AVL_TREE; }

void dc__tree_destroy(void* obj, KValue self) {
    DcTree* t = obj;
    // Recorrido iterativo con pila explícita: suelta cada entrada
    size_t cap = 64, n = 0;
    DcEntry** stack = malloc(cap * sizeof(DcEntry*));
    if (t->root && stack) stack[n++] = t->root;
    while (n) {
        DcEntry* e = stack[--n];
        DcEntry* kids[2] = { e->left, e->right };
        e->left = e->right = NULL;
        for (int k = 0; k < 2; k++) {
            if (!kids[k]) continue;
            if (n == cap) {
                DcEntry** ns = realloc(stack, cap * 2 * sizeof(DcEntry*));
                if (!ns) break;
                stack = ns; cap *= 2;
            }
            stack[n++] = kids[k];
        }
        dc_release(dc__self_of(e));
    }
    free(stack);
    t->root = NULL;
    t->size = 0;
}

KValue dc_tree_new(void) {
    dc_init();
    DcTree* t;
    KValue v = arena_alloc(TYPE_AVL_TREE, (void**)&t);
    if (!t) return KV_NULL;
    atomic_init(&t->obj.type, TYPE_AVL_TREE);
    return v;
}

static DcTree* get_tree(KValue v) { return dc_is_tree(v) ? arena_get(v) : NULL; }

static inline int h(DcEntry* e) { return e ? e->height : 0; }
static inline void fix(DcEntry* e) { int a = h(e->left), b = h(e->right); e->height = (a > b ? a : b) + 1; }

static DcEntry* rot_right(DcEntry* y) {
    DcEntry* x = y->left;
    y->left = x->right;
    x->right = y;
    fix(y); fix(x);
    return x;
}

static DcEntry* rot_left(DcEntry* x) {
    DcEntry* y = x->right;
    x->right = y->left;
    y->left = x;
    fix(x); fix(y);
    return y;
}

static DcEntry* balance(DcEntry* n) {
    fix(n);
    int bf = h(n->left) - h(n->right);
    if (bf > 1) {
        if (h(n->left->left) < h(n->left->right)) n->left = rot_left(n->left);
        return rot_right(n);
    }
    if (bf < -1) {
        if (h(n->right->right) < h(n->right->left)) n->right = rot_right(n->right);
        return rot_left(n);
    }
    return n;
}

// Inserción recursiva (la altura es O(log n): ≤ 1,44·log2(n)).
// *replaced = true si la clave ya existía (se reemplaza el valor).
static DcEntry* insert(DcEntry* node, DcEntry* e, bool* replaced) {
    if (!node) {
        e->left = e->right = NULL;
        e->height = 1;
        return e;
    }
    int c = strcmp(e->key, node->key);
    if (c < 0) node->left = insert(node->left, e, replaced);
    else if (c > 0) node->right = insert(node->right, e, replaced);
    else {
        *replaced = true;
        KValue nv = e->value;
        dc_retain(nv);
        KValue old = node->value;
        node->value = nv;
        dc_release(old);
        return node;
    }
    return *replaced ? node : balance(node);
}

bool dc_tree_insert(KValue tv, KValue entry) {
    if (!dc_is_tree(tv) || !kv_is_handle(entry) || kv_handle_type(entry) != TYPE_ENTRY) {
        dc_release(entry);
        return false;
    }
    if (dc_slot_flags(tv) & SLOT_FROZEN) {
        LOG_ERROR("dc_tree_insert: el árbol está congelado");
        dc_release(entry);
        return false;
    }
    DcTree* t = arena_get(tv);
    DcEntry* e = arena_get(entry);
    if (!t || !e) { dc_release(entry); return false; }
    bool replaced = false;
    t->root = insert(t->root, e, &replaced);
    if (replaced) dc_release(entry);   // la entrada nueva sobra; size no cambia
    else { t->size++; t->epoch++; }
    return true;
}

static DcEntry* find(DcTree* t, const char* key) {
    if (!t || !key) return NULL;
    DcEntry* n = t->root;
    while (n) {
        int c = strcmp(key, n->key);
        if (c == 0) return n;
        n = c < 0 ? n->left : n->right;
    }
    return NULL;
}

KValue* dc_tree_cell(KValue tv, const char* key) {
    DcEntry* e = find(dc_is_tree(tv) ? arena_get(tv) : NULL, key);
    return e ? &e->value : NULL;
}

uint32_t dc_tree_epoch(KValue tv) {
    DcTree* t = dc_is_tree(tv) ? arena_get(tv) : NULL;
    return t ? t->epoch : 0;
}

KValue dc_tree_get(KValue tv, const char* key) {
    DcEntry* e = find(get_tree(tv), key);
    return e ? e->value : KV_NULL;
}

bool dc_tree_has(KValue tv, const char* key) { return find(get_tree(tv), key) != NULL; }

uint32_t dc_tree_size(KValue tv) {
    DcTree* t = get_tree(tv);
    return t ? t->size : 0;
}

int dc_tree_height(KValue tv) {
    DcTree* t = get_tree(tv);
    return t ? h(t->root) : 0;
}

void dc_tree_foreach(KValue tv, DcEntryVisitor fn, void* ud) {
    DcTree* t = get_tree(tv);
    if (!t || !fn) return;
    // En orden, iterativo (la altura es pequeña: pila fija de 96)
    DcEntry* stack[96];
    int n = 0;
    DcEntry* cur = t->root;
    while (cur || n) {
        while (cur) {
            if (n == 96) return;   // imposible con un AVL de < 2^64 nodos
            stack[n++] = cur;
            cur = cur->left;
        }
        cur = stack[--n];
        if (!fn(cur->key, cur->value, ud)) return;
        cur = cur->right;
    }
}
