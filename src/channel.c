/**
 * @file channel.c
 * @brief Canales (plan 4.5). El mutex del canal ordena la memoria: lo que se
 * escribió antes de enviar es visible al recibir.
 */
#include "chaos.h"
#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include "channel.h"
#include "logging.h"

bool dc_is_channel(KValue v) { return kv_is_handle(v) && kv_handle_type(v) == TYPE_CHANNEL; }

void dc__channel_destroy(void* obj, KValue self) {
    DcChannel* c = obj;
    for (uint32_t i = 0; i < c->count; i++) dc_release(c->ring[(c->head + i) % c->capacity]);
    free(c->ring);
    c->ring = NULL;
    pthread_cond_destroy(&c->not_empty);
    pthread_cond_destroy(&c->not_full);
    pthread_mutex_destroy(&c->mu);
}

KValue dc_channel_new(uint32_t capacity) {
    dc_init();
    DcChannel* c;
    KValue v = arena_alloc_shared(TYPE_CHANNEL, (void**)&c);
    if (!c) return KV_NULL;
    atomic_init(&c->obj.type, TYPE_CHANNEL);
    c->capacity = capacity ? capacity : 64;
    c->ring = malloc(c->capacity * sizeof(KValue));
    if (!c->ring) { dc_release(v); return KV_NULL; }
    pthread_mutex_init(&c->mu, NULL);
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&c->not_empty, &ca);
    pthread_cond_init(&c->not_full, &ca);
    pthread_condattr_destroy(&ca);
    return v;
}

static DcChannel* get_ch(KValue v) { return dc_is_channel(v) ? arena_get(v) : NULL; }

static void deadline_after(struct timespec* ts, int ms) {
    clock_gettime(CLOCK_MONOTONIC, ts);
    ts->tv_sec += ms / 1000;
    ts->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) { ts->tv_sec++; ts->tv_nsec -= 1000000000L; }
}

static bool send_impl(KValue chv, KValue msg, bool wait) {
    DcChannel* c = get_ch(chv);
    if (!c) return false;
    KValue m = dc_share(msg);   // fuera del candado
    if (kv_is_handle(msg) && kv_is_null(m)) return false;
    pthread_mutex_lock(&c->mu); DC_CHAOS_YIELD();
    while (c->count == c->capacity && !c->closed && wait) pthread_cond_wait(&c->not_full, &c->mu);
    if (c->closed || c->count == c->capacity) {
        pthread_mutex_unlock(&c->mu);
        dc_release(m);
        return false;
    }
    c->ring[(c->head + c->count) % c->capacity] = m;
    c->count++;
    pthread_cond_signal(&c->not_empty);
    pthread_mutex_unlock(&c->mu);
    return true;
}

bool dc_channel_send(KValue ch, KValue msg)     { return send_impl(ch, msg, true); }
bool dc_channel_try_send(KValue ch, KValue msg) { return send_impl(ch, msg, false); }

bool dc_channel_recv(KValue chv, KValue* out, int timeout_ms) {
    DcChannel* c = get_ch(chv);
    if (out) *out = KV_NULL;
    if (!c) return false;
    struct timespec deadline;
    if (timeout_ms > 0) deadline_after(&deadline, timeout_ms);
    pthread_mutex_lock(&c->mu); DC_CHAOS_YIELD();
    while (c->count == 0 && !c->closed) {
        if (timeout_ms == 0) break;
        if (timeout_ms < 0) {
            pthread_cond_wait(&c->not_empty, &c->mu);
        } else if (pthread_cond_timedwait(&c->not_empty, &c->mu, &deadline) == ETIMEDOUT) {
            break;
        }
    }
    if (c->count == 0) {
        pthread_mutex_unlock(&c->mu);
        return false;
    }
    KValue m = c->ring[c->head];
    c->head = (c->head + 1) % c->capacity;
    c->count--;
    pthread_cond_signal(&c->not_full);
    pthread_mutex_unlock(&c->mu);
    if (out) *out = m;
    else dc_release(m);
    return true;
}

void dc_channel_close(KValue chv) {
    DcChannel* c = get_ch(chv);
    if (!c) return;
    pthread_mutex_lock(&c->mu); DC_CHAOS_YIELD();
    c->closed = true;
    pthread_cond_broadcast(&c->not_empty);
    pthread_cond_broadcast(&c->not_full);
    pthread_mutex_unlock(&c->mu);
}

uint32_t dc_channel_len(KValue chv) {
    DcChannel* c = get_ch(chv);
    if (!c) return 0;
    pthread_mutex_lock(&c->mu); DC_CHAOS_YIELD();
    uint32_t n = c->count;
    pthread_mutex_unlock(&c->mu);
    return n;
}

bool dc_channel_is_closed(KValue chv) {
    DcChannel* c = get_ch(chv);
    if (!c) return true;
    pthread_mutex_lock(&c->mu); DC_CHAOS_YIELD();
    bool closed = c->closed;
    pthread_mutex_unlock(&c->mu);
    return closed;
}
