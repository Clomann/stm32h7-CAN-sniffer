#include "Channel.h"

#include <stddef.h>
#include <string.h>

_Static_assert(
    (CHANNEL_SLOTS & (CHANNEL_SLOTS - 1U)) == 0U,
    "CHANNEL_SLOTS must be a power of two"
);

/* Index loads/stores with acquire/release ordering: the slot is written
 * before the head that publishes it, and read before the tail that frees it.
 * On the Cortex-M7 GCC emits DMB for these. */
static uint32_t Channel_Load(const uint32_t *index)
{
    return __atomic_load_n(index, __ATOMIC_ACQUIRE);
}

static void Channel_Store(uint32_t *index, uint32_t value)
{
    __atomic_store_n(index, value, __ATOMIC_RELEASE);
}

void Channel_Init(ChannelType *ch)
{
    memset(ch, 0, sizeof(*ch));
}

void Channel_SetNotify(ChannelType *ch, void (*notify)(void *ctx), void *ctx)
{
    ch->notify     = notify;
    ch->notify_ctx = ctx;
}

ChannelStatusType Channel_Send(
    ChannelType *ch,
    ChannelPrioType prio,
    uint16_t type,
    const void *payload,
    uint16_t len
)
{
    ChannelRingType *ring;
    ChannelFrameType *slot;
    uint32_t head;

    if ((prio >= CHANNEL_PRIO_COUNT) || (len > CHANNEL_PAYLOAD_MAX)
        || ((NULL == payload) && (0U != len)))
    {
        return CHANNEL_E_PARAM;
    }

    ring = &ch->rings[prio];
    head = ring->head;

    if ((head - Channel_Load(&ring->tail)) >= CHANNEL_SLOTS)
    {
        return CHANNEL_E_FULL;
    }

    slot       = &ring->slots[head & (CHANNEL_SLOTS - 1U)];
    slot->type = type;
    slot->len  = len;
    slot->seq  = ch->seq++;
    if (0U != len)
    {
        memcpy(slot->payload, payload, len);
    }

    Channel_Store(&ring->head, head + 1U);

    if (NULL != ch->notify)
    {
        ch->notify(ch->notify_ctx);
    }

    return CHANNEL_E_OK;
}

ChannelStatusType Channel_Receive(ChannelType *ch, ChannelFrameType *out)
{
    for (uint32_t prio = 0U; prio < (uint32_t)CHANNEL_PRIO_COUNT; prio++)
    {
        ChannelRingType *ring = &ch->rings[prio];
        uint32_t tail         = ring->tail;
        const ChannelFrameType *slot;

        if (Channel_Load(&ring->head) == tail)
        {
            continue;
        }

        slot      = &ring->slots[tail & (CHANNEL_SLOTS - 1U)];
        out->type = slot->type;
        out->len  = slot->len;
        out->seq  = slot->seq;
        memcpy(out->payload, slot->payload, slot->len);

        Channel_Store(&ring->tail, tail + 1U);

        return CHANNEL_E_OK;
    }

    return CHANNEL_E_EMPTY;
}
