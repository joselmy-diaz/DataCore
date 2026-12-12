/**
 * @file channel.h
 * @brief Canales entre hilos (plan 4.5): anillo con mutex y dos variables de
 * condición. Todo lo que hoy es una cola entre hilos (acciones de waiters,
 * resultados, mensajes del Server) pasa por aquí.
 */
#ifndef DATACORE_CHANNEL_H
#define DATACORE_CHANNEL_H

#include <pthread.h>
#include "shared.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    DcObjHeader     obj;
    pthread_mutex_t mu;
    pthread_cond_t  not_empty;
    pthread_cond_t  not_full;
    KValue*         ring;
    uint32_t        capacity;
    uint32_t        head;      // siguiente a leer
    uint32_t        count;
    bool            closed;
} DcChannel;

/** Canal compartido de `capacity` mensajes (0 = 64). */
KValue dc_channel_new(uint32_t capacity);
bool   dc_is_channel(KValue v);
/** Comparte el mensaje (dc_share) y lo encola; espera si está lleno.
 *  Falla si el canal está cerrado. El que envía conserva su referencia. */
bool   dc_channel_send(KValue ch, KValue msg);
/** Como send pero sin esperar: falla si está lleno. */
bool   dc_channel_try_send(KValue ch, KValue msg);
/** Recibe un mensaje (el que recibe es dueño de la referencia).
 *  timeout_ms < 0: espera sin límite; 0: no espera. Falla por tiempo
 *  agotado o si el canal está cerrado y vacío. */
bool   dc_channel_recv(KValue ch, KValue* out, int timeout_ms);
/** Cierra: despierta a todos; los mensajes pendientes se pueden seguir recibiendo. */
void   dc_channel_close(KValue ch);
uint32_t dc_channel_len(KValue ch);
/** El canal está cerrado (puede quedar algún mensaje por recibir). */
bool     dc_channel_is_closed(KValue ch);

#ifdef __cplusplus
}
#endif

#endif
