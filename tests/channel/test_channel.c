#include "unity.h"
#include "Channel.h"

#include <string.h>

static ChannelType Ch;
static uint32_t NotifyCalls;
static void *NotifyCtx;

void setUp(void)
{
    Channel_Init(&Ch);
    NotifyCalls = 0U;
    NotifyCtx   = NULL;
}

void tearDown(void)
{
}

static void test_notify(void *ctx)
{
    NotifyCalls++;
    NotifyCtx = ctx;
}

static void send_u32(ChannelPrioType prio, uint16_t type, uint32_t value)
{
    TEST_ASSERT_EQUAL(
        CHANNEL_E_OK,
        Channel_Send(&Ch, prio, type, &value, sizeof(value))
    );
}

static uint32_t receive_u32(uint16_t expected_type)
{
    ChannelFrameType frame;
    uint32_t value;

    TEST_ASSERT_EQUAL(CHANNEL_E_OK, Channel_Receive(&Ch, &frame));
    TEST_ASSERT_EQUAL_UINT16(expected_type, frame.type);
    TEST_ASSERT_EQUAL_UINT16(sizeof(value), frame.len);
    memcpy(&value, frame.payload, sizeof(value));

    return value;
}

static void test_high_priority_first(void)
{
    send_u32(CHANNEL_PRIO_NORMAL, 1U, 10U);
    send_u32(CHANNEL_PRIO_NORMAL, 1U, 11U);
    send_u32(CHANNEL_PRIO_HIGH, 2U, 20U);

    TEST_ASSERT_EQUAL_UINT32(20U, receive_u32(2U));
    TEST_ASSERT_EQUAL_UINT32(10U, receive_u32(1U));
    TEST_ASSERT_EQUAL_UINT32(11U, receive_u32(1U));
}

static void test_full_per_priority(void)
{
    uint32_t value = 0U;

    for (uint32_t i = 0U; i < CHANNEL_SLOTS; i++)
    {
        send_u32(CHANNEL_PRIO_NORMAL, 1U, i);
    }

    TEST_ASSERT_EQUAL(
        CHANNEL_E_FULL,
        Channel_Send(&Ch, CHANNEL_PRIO_NORMAL, 1U, &value, sizeof(value))
    );
    /* The other priority has its own slots. */
    send_u32(CHANNEL_PRIO_HIGH, 2U, 99U);

    /* The rejected frame left the queued ones intact. */
    TEST_ASSERT_EQUAL_UINT32(99U, receive_u32(2U));
    TEST_ASSERT_EQUAL_UINT32(0U, receive_u32(1U));

    /* One slot free again. */
    send_u32(CHANNEL_PRIO_NORMAL, 1U, 100U);
}

static void test_wrap_around(void)
{
    /* Several laps with a partly filled ring, so head and tail wrap at
     * different slots. */
    uint32_t next_in  = 0U;
    uint32_t next_out = 0U;

    for (uint32_t lap = 0U; lap < 5U * CHANNEL_SLOTS; lap++)
    {
        send_u32(CHANNEL_PRIO_NORMAL, 1U, next_in++);
        send_u32(CHANNEL_PRIO_NORMAL, 1U, next_in++);
        TEST_ASSERT_EQUAL_UINT32(next_out++, receive_u32(1U));
        TEST_ASSERT_EQUAL_UINT32(next_out++, receive_u32(1U));
    }
}

static void test_free_running_index_overflow(void)
{
    /* The indices are free-running; start just below UINT32_MAX. */
    Ch.rings[CHANNEL_PRIO_NORMAL].head = UINT32_MAX - 2U;
    Ch.rings[CHANNEL_PRIO_NORMAL].tail = UINT32_MAX - 2U;

    for (uint32_t i = 0U; i < CHANNEL_SLOTS; i++)
    {
        send_u32(CHANNEL_PRIO_NORMAL, 1U, i);
    }
    TEST_ASSERT_EQUAL(
        CHANNEL_E_FULL,
        Channel_Send(&Ch, CHANNEL_PRIO_NORMAL, 1U, NULL, 0U)
    );
    for (uint32_t i = 0U; i < CHANNEL_SLOTS; i++)
    {
        TEST_ASSERT_EQUAL_UINT32(i, receive_u32(1U));
    }
}

static void test_seq_counts_sent_frames(void)
{
    ChannelFrameType frame;

    send_u32(CHANNEL_PRIO_NORMAL, 1U, 0U);
    send_u32(CHANNEL_PRIO_HIGH, 1U, 0U);

    TEST_ASSERT_EQUAL(CHANNEL_E_OK, Channel_Receive(&Ch, &frame));
    TEST_ASSERT_EQUAL_UINT32(1U, frame.seq);
    TEST_ASSERT_EQUAL(CHANNEL_E_OK, Channel_Receive(&Ch, &frame));
    TEST_ASSERT_EQUAL_UINT32(0U, frame.seq);
}

static void test_notify_after_each_send(void)
{
    int ctx;
    uint32_t value = 0U;

    Channel_SetNotify(&Ch, test_notify, &ctx);

    send_u32(CHANNEL_PRIO_NORMAL, 1U, 0U);
    send_u32(CHANNEL_PRIO_HIGH, 1U, 0U);
    TEST_ASSERT_EQUAL_UINT32(2U, NotifyCalls);
    TEST_ASSERT_EQUAL_PTR(&ctx, NotifyCtx);

    /* No notify for a frame that was not sent. */
    TEST_ASSERT_EQUAL(
        CHANNEL_E_PARAM,
        Channel_Send(&Ch, CHANNEL_PRIO_NORMAL, 1U, &value, 0xFFFFU)
    );
    TEST_ASSERT_EQUAL_UINT32(2U, NotifyCalls);
}

static void test_invalid_parameters(void)
{
    uint8_t payload[CHANNEL_PAYLOAD_MAX + 1U] = {0};
    ChannelFrameType frame;

    TEST_ASSERT_EQUAL(
        CHANNEL_E_PARAM,
        Channel_Send(&Ch, CHANNEL_PRIO_COUNT, 1U, payload, 1U)
    );
    TEST_ASSERT_EQUAL(
        CHANNEL_E_PARAM,
        Channel_Send(&Ch, CHANNEL_PRIO_NORMAL, 1U, payload, sizeof(payload))
    );
    TEST_ASSERT_EQUAL(
        CHANNEL_E_PARAM,
        Channel_Send(&Ch, CHANNEL_PRIO_NORMAL, 1U, NULL, 1U)
    );
    TEST_ASSERT_EQUAL(CHANNEL_E_EMPTY, Channel_Receive(&Ch, &frame));
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_high_priority_first);
    RUN_TEST(test_full_per_priority);
    RUN_TEST(test_wrap_around);
    RUN_TEST(test_free_running_index_overflow);
    RUN_TEST(test_seq_counts_sent_frames);
    RUN_TEST(test_notify_after_each_send);
    RUN_TEST(test_invalid_parameters);

    return UNITY_END();
}
