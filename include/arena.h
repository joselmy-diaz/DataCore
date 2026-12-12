/**
 * @file arena.h
 * @brief Arena de objetos con handles, heaps por VM y registro de tipos
 *        (plan 4.1, 4.3 y 5.2).
 *
 * - Un pool por tipo, con chunks de slots que nunca se mueven ni se liberan
 *   hasta dc_shutdown(): el puntero de arena_get es estable mientras el
 *   objeto viva.
 * - Cada slot tiene un SlotMeta con el estado atómico
 *   (gen | flags | dueño | srefs) y el contador local (lrefs).
 * - Cada heap (VM o hilo) guarda una caché de índices libres por tipo: el
 *   camino común de asignar y liberar no toma candados.
 * - El heap compartido (id 0) asigna bajo el grow_lock del pool.
 */
#ifndef DATACORE_ARENA_H
#define DATACORE_ARENA_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "kvalue.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// Metadatos de slot
// ---------------------------------------------------------------------------

enum {
    SLOT_LIVE     = 1,
    SLOT_SHARED   = 2,
    SLOT_FROZEN   = 4,
    SLOT_IMMORTAL = 8,
};

/* state: gen (11 bits, 63–53) | flags (5 bits, 52–48) | owner (16, 47–32) | srefs (32, 31–0) */
#define DC_ST_GEN_SHIFT    53
#define DC_ST_FLAGS_SHIFT  48
#define DC_ST_OWNER_SHIFT  32
#define DC_ST_SREFS_MASK   0xFFFFFFFFull
#define DC_ST_GEN(st)      ((uint32_t)((st) >> DC_ST_GEN_SHIFT) & KV_GEN_MASK)
#define DC_ST_FLAGS(st)    ((uint32_t)((st) >> DC_ST_FLAGS_SHIFT) & 0x1Fu)
#define DC_ST_OWNER(st)    ((uint16_t)((st) >> DC_ST_OWNER_SHIFT))
#define DC_ST_SREFS(st)    ((uint32_t)((st) & DC_ST_SREFS_MASK))
#define DC_ST_MAKE(gen, flags, owner, srefs) \
    (((uint64_t)((gen) & KV_GEN_MASK) << DC_ST_GEN_SHIFT) | \
     ((uint64_t)((flags) & 0x1Fu) << DC_ST_FLAGS_SHIFT) | \
     ((uint64_t)(owner) << DC_ST_OWNER_SHIFT) | ((uint64_t)(srefs) & DC_ST_SREFS_MASK))

typedef struct {
    _Atomic uint64_t state;   // gen:11 | flags:5 | owner:16 | srefs:32
    uint32_t         lrefs;   // contador local (solo el dueño, no atómico)
    uint32_t         next_free;
} SlotMeta;                   // 16 B

// ---------------------------------------------------------------------------
// Heaps
// ---------------------------------------------------------------------------

typedef struct {
    uint32_t* idx;
    uint32_t  count;
    uint32_t  cap;
} IndexCache;

typedef struct KHeap {
    uint16_t   id;              // 0 = compartido
    IndexCache caches[256];
    size_t     live, bytes;     // estadísticas (solo el dueño las escribe)
    const char* name;
} KHeap;

#define DC_SHARED_HEAP_ID 0
#define DC_MAX_HEAPS      65535

/** Heap de la VM (o del hilo) que corre en este hilo. El scheduler lo fija. */
extern _Thread_local KHeap* tls_heap;

KHeap* dc_heap_create(const char* name);
/** Devuelve los índices cacheados y, en Debug, lista los objetos que quedan.
 *  Devuelve cuántos objetos seguían vivos. */
size_t dc_heap_destroy(KHeap* heap);
/** Heap actual; si el hilo no tiene, crea uno propio del hilo. */
KHeap* dc_current_heap(void);
/** Cambia el heap del hilo y devuelve el anterior. */
KHeap* dc_heap_enter(KHeap* heap);
size_t dc_heap_live(const KHeap* heap);
size_t dc_shared_live(void);

// ---------------------------------------------------------------------------
// Registro de tipos
// ---------------------------------------------------------------------------

/** Libera la memoria propia del objeto y suelta sus hijos. No libera el slot. */
typedef void (*DcDestroyFn)(void* obj, KValue self);
struct DcShareCtx;
/** Copia profunda del objeto al heap compartido (plan 4.4). */
typedef KValue (*DcShareFn)(KValue v, struct DcShareCtx* ctx);

typedef struct Pool {
    uint8_t            type;
    uint32_t           slot_size;     // tamaño del objeto
    uint32_t           stride;        // 8 (cabecera self) + objeto, alineado a 8
    uint32_t           chunk_shift;   // slots por chunk = 1 << chunk_shift
    uint32_t           max_chunks;
    uint32_t           max_index;     // índice válido más alto
    DcDestroyFn        destroy;
    DcShareFn          share;
    const char*        name;
    _Atomic(uint8_t*)*  data;         // [max_chunks]
    _Atomic(SlotMeta*)* meta;         // [max_chunks]
    pthread_mutex_t    grow_lock;     // solo para crear chunks y repartir índices
    uint32_t           global_free;   // lista libre global (bajo grow_lock)
    uint32_t           global_free_count;
    _Atomic uint32_t   next_index;    // siguiente índice nunca usado (empieza en 1)
} Pool;

extern _Atomic(Pool*) dc_pools[256];

bool dc_type_register(uint8_t type, uint32_t size, DcDestroyFn destroy, DcShareFn share,
                      const char* name);
/** Igual que dc_type_register pero con un límite de índices propio (tests). */
bool dc_type_register_ex(uint8_t type, uint32_t size, DcDestroyFn destroy, DcShareFn share,
                         const char* name, uint32_t max_index);
/** Reserva un tipo libre en 128–255 (plugins). Devuelve -1 si no queda ninguno. */
int  dc_type_alloc(uint32_t size, DcDestroyFn destroy, DcShareFn share, const char* name);
bool dc_type_is_registered(uint8_t type);
const char* dc_type_name(uint8_t type);
/** Busca un tipo de plugin por nombre (-1 si no existe). */
int  dc_type_find(const char* name);

// ---------------------------------------------------------------------------
// Inicio y fin
// ---------------------------------------------------------------------------

/** Inicializa DataCore (idempotente y seguro entre hilos). */
void dc_init(void);
/** Libera todos los chunks. Ningún handle sirve después. */
void dc_shutdown(void);

// ---------------------------------------------------------------------------
// Asignación y acceso
// ---------------------------------------------------------------------------

/** Asigna un objeto en el heap actual (lrefs = 1). El objeto sale a ceros. */
KValue arena_alloc(uint8_t type, void** out);
/** Asigna un objeto en el heap compartido (srefs = 1). */
KValue arena_alloc_shared(uint8_t type, void** out);
/** Devuelve el slot al pool sin llamar al destructor (lo usa dc_release). */
void   arena_free(KValue v);

/** Comprobación de dueño (Debug): activa por defecto si no hay NDEBUG. */
void dc_set_owner_checks(bool on);
bool dc_owner_checks_enabled(void);
_Noreturn void dc__owner_violation(KValue v, uint16_t owner, uint16_t current);

static inline SlotMeta* dc__meta(const Pool* p, uint32_t idx) {
    SlotMeta* chunk = atomic_load_explicit(&p->meta[idx >> p->chunk_shift], memory_order_acquire);
    return chunk ? &chunk[idx & ((1u << p->chunk_shift) - 1u)] : NULL;
}

static inline uint8_t* dc__slot(const Pool* p, uint32_t idx) {
    uint8_t* chunk = atomic_load_explicit(&p->data[idx >> p->chunk_shift], memory_order_acquire);
    return chunk ? chunk + (size_t)(idx & ((1u << p->chunk_shift) - 1u)) * p->stride : NULL;
}

/** Valida el handle y devuelve el pool, el meta y el estado leído (acquire). */
static inline bool dc__validate(KValue v, Pool** pp, SlotMeta** mp, uint64_t* stp) {
    if (!kv_is_handle(v)) return false;
    Pool* p = atomic_load_explicit(&dc_pools[kv_handle_type(v)], memory_order_acquire);
    if (!p) return false;
    uint32_t idx = kv_handle_index(v);
    if (idx == 0 || idx >= atomic_load_explicit(&p->next_index, memory_order_acquire)) return false;
    SlotMeta* m = dc__meta(p, idx);
    if (!m) return false;
    uint64_t st = atomic_load_explicit(&m->state, memory_order_acquire);
    if (!(DC_ST_FLAGS(st) & SLOT_LIVE)) return false;
    if (DC_ST_GEN(st) != kv_handle_gen(v)) return false;
#if KV_HAS_SHARED_BIT
    if (((DC_ST_FLAGS(st) & SLOT_SHARED) != 0) != kv_handle_shared(v)) return false;
#endif
    *pp = p; *mp = m; *stp = st;
    return true;
}

/** Puntero al objeto sin comprobar el dueño (rutas calientes de la VM y depuración). */
static inline void* arena_get_unchecked(KValue v) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!dc__validate(v, &p, &m, &st)) return NULL;
    return dc__slot(p, kv_handle_index(v)) + 8;
}

/** Puntero al objeto, o NULL si el handle no es válido (liberado, viejo...). */
static inline void* arena_get(KValue v) {
    Pool* p; SlotMeta* m; uint64_t st;
    if (!dc__validate(v, &p, &m, &st)) return NULL;
#ifndef NDEBUG
    if (!(DC_ST_FLAGS(st) & (SLOT_SHARED | SLOT_IMMORTAL)) && dc_owner_checks_enabled()) {
        uint16_t cur = tls_heap ? tls_heap->id : 0xFFFF;
        if (DC_ST_OWNER(st) != cur) dc__owner_violation(v, DC_ST_OWNER(st), cur);
    }
#endif
    return dc__slot(p, kv_handle_index(v)) + 8;
}

/** Flags del slot (SLOT_*), 0 si el handle no es válido. */
uint32_t dc_slot_flags(KValue v);
/** Añade flags (SLOT_FROZEN, SLOT_IMMORTAL) a un slot vivo. */
void dc_slot_add_flags(KValue v, uint32_t flags);
static inline bool dc_is_frozen(KValue v) { return kv_is_handle(v) && (dc_slot_flags(v) & SLOT_FROZEN); }
static inline bool dc_is_shared(KValue v) { return kv_is_handle(v) && (dc_slot_flags(v) & SLOT_SHARED); }
/** El handle guardado en la cabecera del slot: de un puntero de arena_get a su KValue. */
static inline KValue dc__self_of(const void* obj) {
    KValue v; memcpy(&v, (const uint8_t*)obj - 8, sizeof v); return v;
}

// ---------------------------------------------------------------------------
// Contadores de referencias (plan 4.2 y 4.3)
// ---------------------------------------------------------------------------

/** +1. Inmediatos e inmortales: nada. Local: lrefs++. Compartido: atómico relaxed. */
void dc_retain(KValue v);
/** -1. Si llega a 0 destruye el objeto (y suelta sus hijos) y libera el slot.
 *  La destrucción es iterativa: no crece la pila con estructuras anidadas. */
void dc_release(KValue v);
/** +1 desde un handle sin referencia propia (p. ej. tras leerlo de root).
 *  Falla si el objeto ya no está vivo; nunca resucita uno que se destruye. */
bool dc_try_retain(KValue v);
/** Marca el objeto como inmortal: retain/release lo ignoran. */
void dc_make_immortal(KValue v);
/** Referencias actuales (lrefs o srefs); 0 si el handle no es válido. */
uint32_t dc_refcount(KValue v);

// ---------------------------------------------------------------------------
// Depuración
// ---------------------------------------------------------------------------

void arena_dump(FILE* out);
void dc_debug_print(FILE* out, KValue v);

#ifdef __cplusplus
}
#endif

#endif /* DATACORE_ARENA_H */
