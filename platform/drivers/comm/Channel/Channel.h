#pragma once

/* Opaque, domain-free message transport between exactly one producer and one
 * consumer (SPSC). A frame is {type, len, seq} + at most
 * CHANNEL_PAYLOAD_MAX bytes; the channel moves it and knows nothing about the
 * type. Bulk data never goes in a frame: it lives in a separate pool and the
 * frame carries an index.
 *
 * Frames sit in fixed-size slots, one ring per priority. Receive takes the
 * highest priority first; order is kept within one priority, not across.
 * Only the producer writes a ring's head, only the consumer its tail, so no
 * lock is needed as long as there is one task (or core) on each end.
 * The storage is part of ChannelType: placing the object places the slots. */

#include <stdint.h>

#define CHANNEL_PAYLOAD_MAX 64U
#define CHANNEL_SLOTS       8U /* per priority, power of two */

typedef uint8_t ChannelStatusType;

#define CHANNEL_E_OK    ((ChannelStatusType)0U)
#define CHANNEL_E_FULL  ((ChannelStatusType)1U)
#define CHANNEL_E_EMPTY ((ChannelStatusType)2U)
#define CHANNEL_E_PARAM ((ChannelStatusType)3U)

typedef uint8_t ChannelPrioType;

#define CHANNEL_PRIO_HIGH   ((ChannelPrioType)0U)
#define CHANNEL_PRIO_NORMAL ((ChannelPrioType)1U)
#define CHANNEL_PRIO_COUNT  ((ChannelPrioType)2U)

typedef struct
{
    uint16_t type;
    uint16_t len;
    uint32_t seq;
    uint8_t payload[CHANNEL_PAYLOAD_MAX];
} ChannelFrameType;

typedef struct
{
    ChannelFrameType slots[CHANNEL_SLOTS];
    uint32_t head; /* producer only; free-running */
    uint32_t tail; /* consumer only; free-running */
} ChannelRingType;

typedef struct
{
    ChannelRingType rings[CHANNEL_PRIO_COUNT];
    uint32_t seq; /* producer only */
    void (*notify)(void *ctx);
    void *notify_ctx;
} ChannelType;

void Channel_Init(ChannelType *ch);

/* Called by the producer after each frame it sends, e.g. to wake the
 * consumer. NULL disables it. Set it before the first send. */
void Channel_SetNotify(ChannelType *ch, void (*notify)(void *ctx), void *ctx);

/* Never blocks. A full ring returns CHANNEL_E_FULL; the sender decides what
 * that means (drop and count an event, error reply to a request). */
ChannelStatusType Channel_Send(
    ChannelType *ch,
    ChannelPrioType prio,
    uint16_t type,
    const void *payload,
    uint16_t len
);

/* Copies the oldest frame of the highest non-empty priority to out.
 * CHANNEL_E_EMPTY if there is none. */
ChannelStatusType Channel_Receive(ChannelType *ch, ChannelFrameType *out);
