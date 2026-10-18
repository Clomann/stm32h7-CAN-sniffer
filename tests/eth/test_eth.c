/*
 * Ethernet/lwIP/HTTP host tests.
 *
 * The production stack is driven through its existing API: http_init() once,
 * then http_poll() while the fake tick advances. The test plays the peer on
 * the wire: it injects frames below ethernetif.c and decodes what the stack
 * transmits.
 *
 * lwIP and the network code keep global state that cannot be reset, so each
 * test runs in its own forked process and starts from a fresh boot.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "unity.h"

#include "main.h"
#include "HttpAbs.h"
#include "lwip/def.h"
#include "lwip/mem.h"
#include "lwip/memp.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/priv/memp_priv.h"

#include "eth_frames.h"
#include "test_app_hooks.h"
#include "test_eth_wire.h"

/* lwip.c */
extern struct netif gnetif;
/* ethernetif.c, LWIP_MEMPOOL_DECLARE(RX_POOL, ...) */
extern const struct memp_desc memp_RX_POOL;

/* Static fallback address MX_LWIP_Init() configures for a DHCP timeout. */
#define DEVICE_IP ETH_IP4(192, 168, 3, 10)
#define PEER_IP   ETH_IP4(192, 168, 3, 1)

/* ethernetif.c: ETHERNETIF_INPUT_POLL_BUDGET, ETH_RX_BUFFER_CNT */
#define RX_POLL_BUDGET 4U
#define RX_POOL_SIZE   24U

#define POLL_STEP_MS     10U
#define DHCP_FALLBACK_MS 60000U
/* app_mdns_poll() restarts mDNS every 30 s */
#define MDNS_RESTART_WINDOW_MS 31000U
#define FRAME_BUF_LEN          TEST_ETH_MAX_FRAME_LEN

static const uint8_t DeviceMac[6] = {0x00, 0x80, 0xE1, 0x00, 0x00, 0x00};
static const uint8_t PeerMac[6]   = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

typedef struct
{
    uint32_t memp_free[MEMP_MAX];
    uint32_t rx_pool_free;
    size_t heap_largest_free;
} PoolSnapshotType;

/* ===== Unity ===== */

void setUp(void)
{
    test_app_hooks_reset();
    test_eth_set_link(true);
    test_eth_reset();

    /* LAN8742_Init() busy-waits 2 s on the tick. */
    test_eth_tick_free_running(true);
    http_init();
    test_eth_tick_free_running(false);
}

void tearDown(void)
{
}

/* ===== tests ===== */

/* 1: ARP */
void test_ARP_request_for_device_ip_gets_reply(void);
void test_ARP_request_for_other_ip_is_ignored(void);

/* 2: ICMP */
void test_ICMP_echo_request_gets_reply_with_same_id_seq_and_data(void);

/* 3: link handling */
void test_link_up_at_boot_brings_netif_up_and_starts_mdns(void);
void test_link_down_takes_netif_down_and_link_up_restores_it(void);
void test_repeated_link_down_and_up_keeps_mdns_working(void);

/* 4: RX budget */
void test_one_poll_reads_at_most_the_rx_budget(void);

/* 5: buffer accounting */
void test_rx_ring_holds_one_buffer_per_descriptor_after_boot(void);
void test_traffic_returns_all_buffers(void);
void test_tx_chain_of_descriptor_count_is_sent_as_one_frame(void);
void test_tx_chain_longer_than_descriptor_count_is_rejected(void);

/* ===== runner: one process per test ===== */

static void run_isolated(UnityTestFunction func, const char *name, int line)
{
    int status = 0;
    pid_t pid;

    (void)fflush(stdout);
    (void)fflush(stderr);

    pid = fork();
    if (pid == 0)
    {
        /* The parent's tally is inherited; count only this test. */
        Unity.TestFailures = 0U;
        UnityDefaultTestRun(func, name, line);
        (void)fflush(stdout);
        /* exit(), not _exit(): LeakSanitizer runs at process exit. */
        exit((Unity.TestFailures != 0U) ? 1 : 0);
    }

    Unity.NumberOfTests++;
    if ((pid < 0) || (waitpid(pid, &status, 0) != pid) || !WIFEXITED(status)
        || (WEXITSTATUS(status) != 0))
    {
        Unity.TestFailures++;
        if ((pid > 0) && WIFSIGNALED(status))
        {
            printf(
                "%s:%d:%s:FAIL: killed by signal %d\n",
                Unity.TestFile,
                line,
                name,
                WTERMSIG(status)
            );
        }
        else if ((pid > 0) && WIFEXITED(status) && (WEXITSTATUS(status) != 1))
        {
            printf(
                "%s:%d:%s:FAIL: exited with status %d\n",
                Unity.TestFile,
                line,
                name,
                WEXITSTATUS(status)
            );
        }
    }
}

#define RUN_ISOLATED(func) run_isolated(func, #func, __LINE__)

int main(void)
{
    UNITY_BEGIN();

    RUN_ISOLATED(test_ARP_request_for_device_ip_gets_reply);
    RUN_ISOLATED(test_ARP_request_for_other_ip_is_ignored);
    RUN_ISOLATED(test_ICMP_echo_request_gets_reply_with_same_id_seq_and_data);
    RUN_ISOLATED(test_link_up_at_boot_brings_netif_up_and_starts_mdns);
    RUN_ISOLATED(test_link_down_takes_netif_down_and_link_up_restores_it);
    RUN_ISOLATED(test_repeated_link_down_and_up_keeps_mdns_working);
    RUN_ISOLATED(test_one_poll_reads_at_most_the_rx_budget);
    RUN_ISOLATED(test_rx_ring_holds_one_buffer_per_descriptor_after_boot);
    RUN_ISOLATED(test_traffic_returns_all_buffers);
    RUN_ISOLATED(test_tx_chain_of_descriptor_count_is_sent_as_one_frame);
    RUN_ISOLATED(test_tx_chain_longer_than_descriptor_count_is_rejected);

    return UNITY_END();
}

/* ===== helpers ===== */

static void poll_for(uint32_t ms)
{
    for (uint32_t t = 0U; t < ms; t += POLL_STEP_MS)
    {
        test_eth_tick_advance(POLL_STEP_MS);
        http_poll();
    }
}

static uint32_t device_ip(void)
{
    return lwip_ntohl(ip4_addr_get_u32(netif_ip4_addr(&gnetif)));
}

/* No DHCP server on the wire: wait for the static fallback address. */
static void bring_up_with_static_ip(void)
{
    for (uint32_t t = 0U; (t < DHCP_FALLBACK_MS) && (device_ip() == 0U);
         t += POLL_STEP_MS)
    {
        test_eth_tick_advance(POLL_STEP_MS);
        http_poll();
    }

    TEST_ASSERT_EQUAL_HEX32_MESSAGE(DEVICE_IP, device_ip(), "no IP address");
}

static void inject(const uint8_t *frame, size_t len)
{
    TEST_ASSERT_TRUE_MESSAGE(test_eth_inject_frame(frame, len), "RX dropped");
}

/* Pops transmitted frames until one of the given EtherType (and, for IPv4,
 * IP protocol; 0 = any) shows up. Earlier frames are discarded. */
static bool
pop_tx_until(uint16_t type, uint8_t ip_proto, uint8_t *buf, EthFrameType *out)
{
    size_t len;

    while ((len = test_eth_pop_tx_frame(buf, FRAME_BUF_LEN)) != 0U)
    {
        TEST_ASSERT_TRUE(eth_frame_parse(buf, len, out));
        if ((out->type == type)
            && ((ip_proto == 0U) || (out->ip.proto == ip_proto)))
        {
            return true;
        }
    }
    return false;
}

static uint32_t count_tx(uint16_t type, uint16_t arp_op)
{
    static uint8_t buf[FRAME_BUF_LEN];
    EthFrameType frame;
    uint32_t count = 0U;
    size_t len;

    while ((len = test_eth_pop_tx_frame(buf, sizeof(buf))) != 0U)
    {
        TEST_ASSERT_TRUE(eth_frame_parse(buf, len, &frame));
        if ((frame.type == type)
            && ((arp_op == 0U) || (frame.arp.op == arp_op)))
        {
            count++;
        }
    }
    return count;
}

static uint32_t count_udp_tx_to_port(uint16_t port)
{
    static uint8_t buf[FRAME_BUF_LEN];
    EthFrameType frame;
    uint32_t count = 0U;
    size_t len;

    while ((len = test_eth_pop_tx_frame(buf, sizeof(buf))) != 0U)
    {
        TEST_ASSERT_TRUE(eth_frame_parse(buf, len, &frame));
        if ((frame.ip.proto == ETH_IP_PROTO_UDP)
            && (frame.udp.dst_port == port))
        {
            count++;
        }
    }
    return count;
}

/* Polls until an mDNS packet (UDP to 5353) goes out or timeout_ms passes. */
static bool wait_for_mdns_tx(uint32_t timeout_ms)
{
    for (uint32_t t = 0U; t < timeout_ms; t += 100U)
    {
        poll_for(100U);
        if (count_udp_tx_to_port(5353U) > 0U)
        {
            return true;
        }
    }
    return false;
}

/* Peer introduces itself with an ARP request, so the device has its MAC. */
static void peer_announce(void)
{
    uint8_t frame[64];
    size_t len = eth_build_arp_request(frame, PeerMac, PEER_IP, DEVICE_IP);

    inject(frame, len);
    http_poll();
    test_eth_clear_tx();
}

static uint32_t memp_free_count(const struct memp_desc *desc)
{
    uint32_t count = 0U;

    for (const struct memp *m = *desc->tab; m != NULL; m = m->next)
    {
        count++;
    }
    return count;
}

/* Largest block mem_malloc() can still hand out (binary search). */
static size_t heap_largest_free(void)
{
    size_t lo = 0U;
    size_t hi = MEM_SIZE;

    while (lo < hi)
    {
        size_t mid = lo + ((hi - lo + 1U) / 2U);
        void *p    = mem_malloc((mem_size_t)mid);

        if (p != NULL)
        {
            mem_free(p);
            lo = mid;
        }
        else
        {
            hi = mid - 1U;
        }
    }
    return lo;
}

static void take_snapshot(PoolSnapshotType *snap)
{
    for (uint32_t i = 0U; i < (uint32_t)MEMP_MAX; i++)
    {
        snap->memp_free[i] = memp_free_count(memp_pools[i]);
    }
    snap->rx_pool_free      = memp_free_count(&memp_RX_POOL);
    snap->heap_largest_free = heap_largest_free();
}

static void assert_snapshot_equal(
    const PoolSnapshotType *expected,
    const PoolSnapshotType *actual
)
{
    for (uint32_t i = 0U; i < (uint32_t)MEMP_MAX; i++)
    {
        char msg[64];

        (void)snprintf(msg, sizeof(msg), "memp pool %u", (unsigned)i);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(
            expected->memp_free[i],
            actual->memp_free[i],
            msg
        );
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(
        expected->rx_pool_free,
        actual->rx_pool_free,
        "RX_POOL"
    );
    TEST_ASSERT_EQUAL_size_t_MESSAGE(
        expected->heap_largest_free,
        actual->heap_largest_free,
        "lwIP heap"
    );
}

static void ping_round_trip(uint16_t seq)
{
    static uint8_t frame[FRAME_BUF_LEN];
    static uint8_t reply[FRAME_BUF_LEN];
    static const uint8_t data[32] = "0123456789abcdefghijklmnopqrstu";
    EthFrameType parsed;
    size_t len;

    len = eth_build_icmp_echo_request(
        frame,
        PeerMac,
        DeviceMac,
        PEER_IP,
        DEVICE_IP,
        0x1234U,
        seq,
        data,
        sizeof(data)
    );
    inject(frame, len);
    http_poll();

    TEST_ASSERT_TRUE_MESSAGE(
        pop_tx_until(ETH_TYPE_IPV4, ETH_IP_PROTO_ICMP, reply, &parsed),
        "no ICMP reply"
    );
    TEST_ASSERT_EQUAL_UINT8(ETH_ICMP_ECHO_REPLY, parsed.icmp.type);
    TEST_ASSERT_EQUAL_UINT16(seq, parsed.icmp.seq);
}

static struct pbuf *alloc_chain(uint32_t links, uint16_t link_len)
{
    struct pbuf *head = NULL;

    for (uint32_t i = 0U; i < links; i++)
    {
        struct pbuf *p = pbuf_alloc(PBUF_RAW, link_len, PBUF_RAM);

        TEST_ASSERT_NOT_NULL(p);
        memset(p->payload, (int)(0xA0U + i), link_len);
        if (head == NULL)
        {
            head = p;
        }
        else
        {
            pbuf_cat(head, p);
        }
    }
    return head;
}

/* ===== 1: ARP ===== */

void test_ARP_request_for_device_ip_gets_reply(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    EthFrameType reply;
    size_t len;

    bring_up_with_static_ip();
    test_eth_clear_tx();

    len = eth_build_arp_request(frame, PeerMac, PEER_IP, DEVICE_IP);
    inject(frame, len);
    http_poll();

    TEST_ASSERT_TRUE_MESSAGE(
        pop_tx_until(ETH_TYPE_ARP, 0U, frame, &reply),
        "no ARP reply"
    );
    TEST_ASSERT_EQUAL_HEX8_ARRAY(PeerMac, reply.dst, 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(DeviceMac, reply.src, 6);
    TEST_ASSERT_EQUAL_UINT16(ETH_ARP_OP_REPLY, reply.arp.op);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(DeviceMac, reply.arp.sender_mac, 6);
    TEST_ASSERT_EQUAL_HEX32(DEVICE_IP, reply.arp.sender_ip);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(PeerMac, reply.arp.target_mac, 6);
    TEST_ASSERT_EQUAL_HEX32(PEER_IP, reply.arp.target_ip);
}

void test_ARP_request_for_other_ip_is_ignored(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    size_t len;

    bring_up_with_static_ip();
    test_eth_clear_tx();

    len = eth_build_arp_request(
        frame,
        PeerMac,
        PEER_IP,
        ETH_IP4(192, 168, 3, 99)
    );
    inject(frame, len);
    http_poll();

    TEST_ASSERT_EQUAL_UINT32(0U, count_tx(ETH_TYPE_ARP, ETH_ARP_OP_REPLY));
}

/* ===== 2: ICMP ===== */

void test_ICMP_echo_request_gets_reply_with_same_id_seq_and_data(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    static const uint8_t data[56] =
        "ping payload 0123456789 abcdefghijklmnopqrstuvwxyz!";
    EthFrameType reply;
    size_t len;

    bring_up_with_static_ip();
    peer_announce();

    len = eth_build_icmp_echo_request(
        frame,
        PeerMac,
        DeviceMac,
        PEER_IP,
        DEVICE_IP,
        0xBEEFU,
        7U,
        data,
        sizeof(data)
    );
    inject(frame, len);
    http_poll();

    TEST_ASSERT_TRUE_MESSAGE(
        pop_tx_until(ETH_TYPE_IPV4, ETH_IP_PROTO_ICMP, frame, &reply),
        "no ICMP reply"
    );
    TEST_ASSERT_EQUAL_HEX8_ARRAY(PeerMac, reply.dst, 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(DeviceMac, reply.src, 6);
    TEST_ASSERT_EQUAL_HEX32(DEVICE_IP, reply.ip.src);
    TEST_ASSERT_EQUAL_HEX32(PEER_IP, reply.ip.dst);
    TEST_ASSERT_EQUAL_UINT8(ETH_ICMP_ECHO_REPLY, reply.icmp.type);
    TEST_ASSERT_EQUAL_HEX16(0xBEEFU, reply.icmp.id);
    TEST_ASSERT_EQUAL_UINT16(7U, reply.icmp.seq);
    TEST_ASSERT_EQUAL_size_t(sizeof(data), reply.icmp.data_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(data, reply.icmp.data, sizeof(data));
}

/* ===== 3: link handling ===== */

void test_link_up_at_boot_brings_netif_up_and_starts_mdns(void)
{
    TEST_ASSERT_TRUE(netif_is_link_up(&gnetif));
    TEST_ASSERT_TRUE(netif_is_up(&gnetif));

    bring_up_with_static_ip();
    test_eth_clear_tx();
    poll_for(3000U);

    TEST_ASSERT_TRUE_MESSAGE(
        count_udp_tx_to_port(5353U) > 0U,
        "no mDNS traffic after getting an address"
    );
}

void test_link_down_takes_netif_down_and_link_up_restores_it(void)
{
    bring_up_with_static_ip();

    test_eth_set_link(false);
    poll_for(200U);

    TEST_ASSERT_FALSE(netif_is_link_up(&gnetif));
    TEST_ASSERT_FALSE(netif_is_up(&gnetif));

    /* MAC is stopped: nothing reaches the wire. */
    test_eth_clear_tx();
    poll_for(5000U);
    TEST_ASSERT_EQUAL_UINT32(0U, test_eth_tx_pending());

    test_eth_set_link(true);
    poll_for(200U);

    TEST_ASSERT_TRUE(netif_is_link_up(&gnetif));
    TEST_ASSERT_TRUE(netif_is_up(&gnetif));

    /* DHCP restarts from scratch and falls back to the static address again.
     * mDNS is re-added at link-up while DHCP then clears the address, so it
     * only resumes with the periodic restart in app_mdns_poll() (30 s). */
    bring_up_with_static_ip();
    test_eth_clear_tx();
    TEST_ASSERT_TRUE_MESSAGE(
        wait_for_mdns_tx(MDNS_RESTART_WINDOW_MS),
        "no mDNS traffic after link came back"
    );
}

void test_repeated_link_down_and_up_keeps_mdns_working(void)
{
    bring_up_with_static_ip();

    for (uint32_t i = 0U; i < 4U; i++)
    {
        test_eth_set_link(false);
        poll_for(200U);
        test_eth_set_link(true);
        poll_for(200U);

        bring_up_with_static_ip();
        test_eth_clear_tx();
        TEST_ASSERT_TRUE_MESSAGE(
            wait_for_mdns_tx(MDNS_RESTART_WINDOW_MS),
            "no mDNS traffic after link came back"
        );
    }
}

/* ===== 4: RX budget ===== */

void test_one_poll_reads_at_most_the_rx_budget(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    const uint32_t frames = RX_POLL_BUDGET + 2U;
    size_t len;

    bring_up_with_static_ip();
    test_eth_clear_tx();

    len = eth_build_arp_request(frame, PeerMac, PEER_IP, DEVICE_IP);
    for (uint32_t i = 0U; i < frames; i++)
    {
        inject(frame, len);
    }
    TEST_ASSERT_EQUAL_UINT32(frames, test_eth_rx_pending());

    http_poll();
    TEST_ASSERT_EQUAL_UINT32(frames - RX_POLL_BUDGET, test_eth_rx_pending());
    TEST_ASSERT_EQUAL_UINT32(
        RX_POLL_BUDGET,
        count_tx(ETH_TYPE_ARP, ETH_ARP_OP_REPLY)
    );

    http_poll();
    TEST_ASSERT_EQUAL_UINT32(0U, test_eth_rx_pending());
    TEST_ASSERT_EQUAL_UINT32(
        frames - RX_POLL_BUDGET,
        count_tx(ETH_TYPE_ARP, ETH_ARP_OP_REPLY)
    );
}

/* ===== 5: buffer accounting ===== */

void test_rx_ring_holds_one_buffer_per_descriptor_after_boot(void)
{
    bring_up_with_static_ip();

    TEST_ASSERT_EQUAL_UINT32(
        RX_POOL_SIZE - ETH_RX_DESC_CNT,
        memp_free_count(&memp_RX_POOL)
    );
}

void test_traffic_returns_all_buffers(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    PoolSnapshotType before;
    PoolSnapshotType after;
    size_t len;

    bring_up_with_static_ip();
    peer_announce();
    take_snapshot(&before);

    for (uint16_t i = 0U; i < 50U; i++)
    {
        ping_round_trip(i);

        len = eth_build_arp_request(frame, PeerMac, PEER_IP, DEVICE_IP);
        inject(frame, len);
        http_poll();
        test_eth_clear_tx();
    }

    take_snapshot(&after);
    assert_snapshot_equal(&before, &after);
}

void test_tx_chain_of_descriptor_count_is_sent_as_one_frame(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    PoolSnapshotType before;
    PoolSnapshotType after;
    struct pbuf *p;

    bring_up_with_static_ip();
    test_eth_clear_tx();
    take_snapshot(&before);

    p = alloc_chain(ETH_TX_DESC_CNT, 20U);
    TEST_ASSERT_EQUAL(ERR_OK, gnetif.linkoutput(&gnetif, p));
    pbuf_free(p);

    TEST_ASSERT_EQUAL_size_t(
        ETH_TX_DESC_CNT * 20U,
        test_eth_pop_tx_frame(frame, sizeof(frame))
    );
    TEST_ASSERT_EQUAL_HEX8(0xA0U, frame[0]);
    TEST_ASSERT_EQUAL_HEX8(
        0xA0U + ETH_TX_DESC_CNT - 1U,
        frame[(ETH_TX_DESC_CNT * 20U) - 1U]
    );

    take_snapshot(&after);
    assert_snapshot_equal(&before, &after);
}

void test_tx_chain_longer_than_descriptor_count_is_rejected(void)
{
    PoolSnapshotType before;
    PoolSnapshotType after;
    struct pbuf *p;

    bring_up_with_static_ip();
    test_eth_clear_tx();
    take_snapshot(&before);

    p = alloc_chain(ETH_TX_DESC_CNT + 1U, 20U);
    TEST_ASSERT_EQUAL(ERR_IF, gnetif.linkoutput(&gnetif, p));
    pbuf_free(p);

    TEST_ASSERT_EQUAL_UINT32(0U, test_eth_tx_pending());
    take_snapshot(&after);
    assert_snapshot_equal(&before, &after);
}
