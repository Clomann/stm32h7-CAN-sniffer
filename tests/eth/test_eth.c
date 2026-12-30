/*
 * Ethernet/lwIP/HTTP host tests.
 *
 * The production stack is driven through its API: EthAbs_Init() once, then
 * EthAbs_Poll() while the fake tick advances. The test plays the peer on
 * the wire: it injects frames below ethernetif.c and decodes what the stack
 * transmits. Tests 8-13 talk HTTP through a minimal TCP client (tcp_peer.c).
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
#include "EthAbs.h"
#include "EthAppPort.h"
#include "NetMsg.h"
#include "NetRequest.h"
#include "SettingsHandler.h"
#include "core_json.h"
#include "fdcan.h"
#include "httpd_post.h"
#include "lwip/apps/fs.h"
#include "lwip/def.h"
#include "lwip/mem.h"
#include "lwip/memp.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/priv/memp_priv.h"

#include "eth_frames.h"
#include "tcp_peer.h"
#include "test_app_hooks.h"
#include "test_eth_wire.h"

/* lwip.c */
extern struct netif gnetif;
/* ethernetif.c, LWIP_MEMPOOL_DECLARE(RX_POOL, ...) */
extern const struct memp_desc memp_RX_POOL;

/* Static fallback address MX_LWIP_Init() configures for a DHCP timeout. */
#define DEVICE_IP ETH_IP4(192, 168, 3, 10)
#define PEER_IP   ETH_IP4(192, 168, 3, 1)

/* What the test's DHCP server hands out */
#define DHCP_SERVER_IP ETH_IP4(192, 168, 3, 1)
#define DHCP_LEASE_IP  ETH_IP4(192, 168, 3, 50)
#define DHCP_NETMASK   ETH_IP4(255, 255, 255, 0)

/* ethernetif.c: ETHERNETIF_INPUT_POLL_BUDGET, ETH_RX_BUFFER_CNT */
#define RX_POLL_BUDGET 4U
#define RX_POOL_SIZE   24U

#define POLL_STEP_MS     10U
#define DHCP_FALLBACK_MS 60000U
/* app_mdns_poll() restarts mDNS every 30 s */
#define MDNS_RESTART_WINDOW_MS 31000U
#define FRAME_BUF_LEN          TEST_ETH_MAX_FRAME_LEN

/* lwipopts.h: TCP_WND left at the lwIP default of 4 * TCP_MSS */
#define DEVICE_TCP_WND (4U * 1460U)
/* lwipopts.h: MEMP_NUM_PARALLEL_HTTPD_CONNS */
#define HTTPD_MAX_CONNS 8U

#define FW_IMAGE_LEN (32U * 1024U)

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
    NetMsg_Init();

    /* LAN8742_Init() busy-waits 2 s on the tick. */
    test_eth_tick_free_running(true);
    TEST_ASSERT_EQUAL(COMM_SUCCESS, EthAbs_Init());
    test_eth_tick_free_running(false);
}

/* Every test also checks the chunk contract (NetChunk.h): no call broke it,
 * and every reply brought back the chunk its request lent. */
void tearDown(void)
{
    uint32_t violations  = NetChunk_Violations();
    uint32_t wrong_chunk = NetRequest_WrongChunkReplies();

    TEST_ASSERT_EQUAL_UINT32(0U, violations);
    TEST_ASSERT_EQUAL_UINT32(0U, wrong_chunk);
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

/* 6: DHCP */
void test_DHCP_boot_sends_discover_from_device_mac(void);
void test_DHCP_first_poll_restarts_discovery_with_new_xid(void);
void test_DHCP_offer_and_ack_assign_the_offered_address(void);
void test_DHCP_without_server_falls_back_to_static_address(void);

/* 7: RX pool exhaustion */
void test_rx_stops_on_exhausted_pool_and_resumes_when_freed(void);

/* 8: HTTP GET */
void test_HTTP_GET_index_returns_the_page_from_fsdata(void);
void test_HTTP_GET_logger_status_returns_json_from_app_getters(void);

/* 9: CGI and settings */
void test_CGI_GET_action_start_calls_the_action_hook(void);
void test_CGI_GET_action_format_calls_the_formatting_hook(void);
void test_CGI_GET_action_format_on_a_full_channel_redirects_with_busy(void);
void test_settings_POST_changes_app_settings_and_redirects(void);
void test_settings_CGI_GET_changes_valid_settings_only(void);

/* 10: firmware POST */
void test_firmware_POST_hands_all_bytes_to_ingest_in_order(void);

/* 11: connection limit */
void test_connection_beyond_the_httpd_limit_is_reset(void);

/* 12: log download */
void test_log_download_streams_the_file_byte_for_byte(void);
void test_log_download_of_a_missing_file_returns_404(void);
void test_log_download_read_error_ends_the_response_early(void);
void test_logs_meta_and_config_render_values_from_the_app(void);

/* 13: IAP pages */
void test_iap_status_reports_the_verify_state(void);
void test_iap_prepare_is_refused_while_the_logger_runs(void);
void test_iap_prepare_erases_the_slot_when_the_logger_is_stopped(void);
void test_iap_apply_is_refused_for_an_unverified_image(void);
void test_iap_apply_requests_a_reboot_for_a_verified_image(void);
void test_iap_prepare_is_refused_while_an_upload_writes_the_slot(void);
void test_iap_prepare_is_refused_while_an_image_is_verified(void);
void test_iap_apply_is_refused_while_the_logger_runs(void);
void test_iap_apply_is_refused_while_an_image_is_verified(void);
void test_iap_apply_is_refused_while_an_upload_writes_the_slot(void);

/* 14: asynchronous completion */
void test_iap_prepare_waits_for_a_late_reply_and_others_are_served(void);
void test_log_download_reads_ahead_into_every_chunk(void);
void test_log_download_closed_by_the_client_frees_its_chunks(void);
void test_log_download_closed_while_its_reads_wait_never_sends_them(void);
void test_log_download_is_not_closed_by_the_close_of_an_earlier_one(void);
void test_log_download_close_waits_for_the_previous_one(void);
void test_log_download_while_one_runs_answers_503_busy(void);
void test_iap_prepare_on_a_full_channel_is_sent_once_there_is_room(void);
void test_requests_waiting_for_room_leave_in_the_order_they_were_sent(void);
void test_iap_prepare_while_one_is_in_flight_answers_503_busy(void);
void test_iap_prepare_reply_of_a_closed_request_does_not_complete_the_next(void
);
void test_iap_prepare_closed_while_waiting_to_be_sent_is_never_sent(void);
void test_iap_prepare_waits_for_a_reply_credit(void);
void test_iap_prepare_is_refused_by_the_app_when_logging_starts_after_the_check(
    void
);
void test_iap_prepare_right_after_an_accepted_start_is_refused(void);
void test_iap_apply_is_refused_by_the_app_when_logging_starts_after_the_check(
    void
);
void test_iap_apply_response_is_out_before_the_reboot_is_requested(void);
void test_iap_apply_clears_the_upload_only_when_accepted(void);
void test_firmware_upload_verify_is_refused_while_the_logger_runs(void);
void test_firmware_upload_verify_is_refused_while_an_image_is_verified(void);
void test_firmware_upload_verify_on_a_full_channel_is_sent_once_there_is_room(
    void
);
void test_firmware_upload_on_a_full_channel_is_refused_before_it_begins(void);
void test_firmware_upload_is_refused_while_the_logger_runs(void);
void test_firmware_upload_is_stopped_when_the_app_refuses_its_verify_reset(void
);
void test_firmware_upload_twice_verifies_both_images(void);
void test_log_start_is_refused_while_an_image_is_verified(void);
void test_log_start_is_refused_while_an_upload_writes_the_slot(void);
void test_log_start_is_refused_by_the_app_when_a_verify_starts_after_the_check(
    void
);
void test_log_start_while_one_is_in_flight_redirects_with_busy(void);
void test_log_stop_is_accepted_while_an_image_is_verified(void);
void test_settings_are_refused_while_the_logger_runs(void);
void test_settings_POST_closed_mid_body_sends_no_settings(void);

/* 15: debug and error pages */
void test_logger_debug_and_errors_render_the_app_values(void);

/* 16: snapshot */
void test_snapshot_publishes_state_at_once_and_counters_after_the_period(void);
void test_status_window_keeps_a_peak_of_a_snapshot_nobody_read(void);
void test_status_window_restarts_after_a_response(void);
void test_can_page_shows_the_settings_just_posted(void);

/* 17: SD card */
void test_api_card_renders_the_card_from_the_snapshot(void);
void test_api_card_shows_a_card_change_at_once(void);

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
    RUN_ISOLATED(test_DHCP_boot_sends_discover_from_device_mac);
    RUN_ISOLATED(test_DHCP_first_poll_restarts_discovery_with_new_xid);
    RUN_ISOLATED(test_DHCP_offer_and_ack_assign_the_offered_address);
    RUN_ISOLATED(test_DHCP_without_server_falls_back_to_static_address);
    RUN_ISOLATED(test_rx_stops_on_exhausted_pool_and_resumes_when_freed);
    RUN_ISOLATED(test_HTTP_GET_index_returns_the_page_from_fsdata);
    RUN_ISOLATED(test_HTTP_GET_logger_status_returns_json_from_app_getters);
    RUN_ISOLATED(test_CGI_GET_action_start_calls_the_action_hook);
    RUN_ISOLATED(test_CGI_GET_action_format_calls_the_formatting_hook);
    RUN_ISOLATED(
        test_CGI_GET_action_format_on_a_full_channel_redirects_with_busy
    );
    RUN_ISOLATED(test_settings_POST_changes_app_settings_and_redirects);
    RUN_ISOLATED(test_settings_CGI_GET_changes_valid_settings_only);
    RUN_ISOLATED(test_firmware_POST_hands_all_bytes_to_ingest_in_order);
    RUN_ISOLATED(test_connection_beyond_the_httpd_limit_is_reset);
    RUN_ISOLATED(test_log_download_streams_the_file_byte_for_byte);
    RUN_ISOLATED(test_log_download_of_a_missing_file_returns_404);
    RUN_ISOLATED(test_log_download_read_error_ends_the_response_early);
    RUN_ISOLATED(test_logs_meta_and_config_render_values_from_the_app);
    RUN_ISOLATED(test_iap_status_reports_the_verify_state);
    RUN_ISOLATED(test_iap_prepare_is_refused_while_the_logger_runs);
    RUN_ISOLATED(test_iap_prepare_erases_the_slot_when_the_logger_is_stopped);
    RUN_ISOLATED(test_iap_apply_is_refused_for_an_unverified_image);
    RUN_ISOLATED(test_iap_apply_requests_a_reboot_for_a_verified_image);
    RUN_ISOLATED(test_iap_prepare_is_refused_while_an_upload_writes_the_slot);
    RUN_ISOLATED(test_iap_prepare_is_refused_while_an_image_is_verified);
    RUN_ISOLATED(test_iap_apply_is_refused_while_the_logger_runs);
    RUN_ISOLATED(test_iap_apply_is_refused_while_an_image_is_verified);
    RUN_ISOLATED(test_iap_apply_is_refused_while_an_upload_writes_the_slot);
    RUN_ISOLATED(test_iap_prepare_waits_for_a_late_reply_and_others_are_served);
    RUN_ISOLATED(test_log_download_reads_ahead_into_every_chunk);
    RUN_ISOLATED(test_log_download_closed_by_the_client_frees_its_chunks);
    RUN_ISOLATED(test_log_download_closed_while_its_reads_wait_never_sends_them
    );
    RUN_ISOLATED(test_log_download_is_not_closed_by_the_close_of_an_earlier_one
    );
    RUN_ISOLATED(test_log_download_close_waits_for_the_previous_one);
    RUN_ISOLATED(test_log_download_while_one_runs_answers_503_busy);
    RUN_ISOLATED(test_iap_prepare_on_a_full_channel_is_sent_once_there_is_room);
    RUN_ISOLATED(
        test_requests_waiting_for_room_leave_in_the_order_they_were_sent
    );
    RUN_ISOLATED(test_iap_prepare_while_one_is_in_flight_answers_503_busy);
    RUN_ISOLATED(
        test_iap_prepare_reply_of_a_closed_request_does_not_complete_the_next
    );
    RUN_ISOLATED(test_iap_prepare_closed_while_waiting_to_be_sent_is_never_sent
    );
    RUN_ISOLATED(test_iap_prepare_waits_for_a_reply_credit);
    RUN_ISOLATED(
        test_iap_prepare_is_refused_by_the_app_when_logging_starts_after_the_check
    );
    RUN_ISOLATED(test_iap_prepare_right_after_an_accepted_start_is_refused);
    RUN_ISOLATED(
        test_iap_apply_is_refused_by_the_app_when_logging_starts_after_the_check
    );
    RUN_ISOLATED(test_iap_apply_response_is_out_before_the_reboot_is_requested);
    RUN_ISOLATED(test_iap_apply_clears_the_upload_only_when_accepted);
    RUN_ISOLATED(test_firmware_upload_verify_is_refused_while_the_logger_runs);
    RUN_ISOLATED(
        test_firmware_upload_verify_is_refused_while_an_image_is_verified
    );
    RUN_ISOLATED(
        test_firmware_upload_verify_on_a_full_channel_is_sent_once_there_is_room
    );
    RUN_ISOLATED(
        test_firmware_upload_on_a_full_channel_is_refused_before_it_begins
    );
    RUN_ISOLATED(test_firmware_upload_is_refused_while_the_logger_runs);
    RUN_ISOLATED(
        test_firmware_upload_is_stopped_when_the_app_refuses_its_verify_reset
    );
    RUN_ISOLATED(test_firmware_upload_twice_verifies_both_images);
    RUN_ISOLATED(test_log_start_is_refused_while_an_image_is_verified);
    RUN_ISOLATED(test_log_start_is_refused_while_an_upload_writes_the_slot);
    RUN_ISOLATED(
        test_log_start_is_refused_by_the_app_when_a_verify_starts_after_the_check
    );
    RUN_ISOLATED(test_log_start_while_one_is_in_flight_redirects_with_busy);
    RUN_ISOLATED(test_log_stop_is_accepted_while_an_image_is_verified);
    RUN_ISOLATED(test_settings_are_refused_while_the_logger_runs);
    RUN_ISOLATED(test_settings_POST_closed_mid_body_sends_no_settings);
    RUN_ISOLATED(test_logger_debug_and_errors_render_the_app_values);
    RUN_ISOLATED(
        test_snapshot_publishes_state_at_once_and_counters_after_the_period
    );
    RUN_ISOLATED(test_status_window_keeps_a_peak_of_a_snapshot_nobody_read);
    RUN_ISOLATED(test_status_window_restarts_after_a_response);
    RUN_ISOLATED(test_can_page_shows_the_settings_just_posted);
    RUN_ISOLATED(test_api_card_renders_the_card_from_the_snapshot);
    RUN_ISOLATED(test_api_card_shows_a_card_change_at_once);

    return UNITY_END();
}

/* ===== helpers ===== */

static void poll_for(uint32_t ms)
{
    for (uint32_t t = 0U; t < ms; t += POLL_STEP_MS)
    {
        test_eth_tick_advance(POLL_STEP_MS);
        EthAbs_Poll();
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
        EthAbs_Poll();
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
    EthAbs_Poll();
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
    EthAbs_Poll();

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

/* Pops transmitted frames until a DHCP client message shows up. */
static bool pop_dhcp_tx(uint8_t *buf, EthFrameType *frame, EthDhcpType *dhcp)
{
    while (pop_tx_until(ETH_TYPE_IPV4, ETH_IP_PROTO_UDP, buf, frame))
    {
        if ((frame->udp.dst_port == ETH_DHCP_SERVER_PORT)
            && eth_dhcp_parse(frame->udp.data, frame->udp.data_len, dhcp))
        {
            return true;
        }
    }
    return false;
}

static void inject_dhcp_reply(uint8_t msg_type, uint32_t xid)
{
    static uint8_t frame[FRAME_BUF_LEN];
    EthDhcpReplyType reply = {
        .msg_type  = msg_type,
        .xid       = xid,
        .your_ip   = DHCP_LEASE_IP,
        .server_ip = DHCP_SERVER_IP,
        .netmask   = DHCP_NETMASK,
        .router    = DHCP_SERVER_IP,
        .lease_s   = 3600U,
    };

    memcpy(reply.client_mac, DeviceMac, sizeof(reply.client_mac));
    inject(frame, eth_build_dhcp_reply(frame, PeerMac, &reply));
}

/* Stands in for lwIP holding on to received frames (e.g. queued TCP data). */
static struct pbuf *HeldRx[RX_POOL_SIZE];
static uint32_t HeldRxCount;

static err_t hold_rx_input(struct pbuf *p, struct netif *inp)
{
    (void)inp;

    if (HeldRxCount >= RX_POOL_SIZE)
    {
        return ERR_MEM; /* ethernetif_input() frees it */
    }
    HeldRx[HeldRxCount] = p;
    HeldRxCount++;
    return ERR_OK;
}

/* CAN settings the SSI tags and the settings POST work on. The firmware
 * registers them from Core0Task0; can.shtml dereferences them. */
static AppConfigType AppSettings;

/* Device has its static address and the peer's MAC; HTTP can start. */
static void bring_up_for_tcp(void)
{
    AppSettings = (AppConfigType){
        .can1 = {.baudrate = 250000U, .mode = FDCAN_MODE_1},
        .can2 = {.baudrate = 250000U, .mode = FDCAN_MODE_1},
    };
    (void)SettingsHandler_Init(&AppSettings);
    /* First snapshot, as Core0Task0 publishes it before its loop. */
    EthAppPortApp_Process();

    bring_up_with_static_ip();
    peer_announce();
    tcp_peer_setup(PeerMac, PEER_IP, DeviceMac, DEVICE_IP);
}

/* One request per connection, as httpd closes after each response. */
static void
http_exchange(TcpPeerType *conn, uint16_t port, const char *req, size_t len)
{
    TEST_ASSERT_TRUE_MESSAGE(tcp_peer_connect(conn, port), "no connection");
    TEST_ASSERT_TRUE_MESSAGE(tcp_peer_send(conn, req, len), "request stuck");
    TEST_ASSERT_TRUE_MESSAGE(tcp_peer_wait_fin(conn), "device did not close");
    TEST_ASSERT_TRUE_MESSAGE(tcp_peer_close(conn), "FIN not ACKed");
}

static void http_get(TcpPeerType *conn, uint16_t port, const char *path)
{
    char req[160];
    int len = snprintf(
        req,
        sizeof(req),
        "GET %s HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n",
        path
    );

    TEST_ASSERT_TRUE((len > 0) && ((size_t)len < sizeof(req)));
    http_exchange(conn, port, req, (size_t)len);
}

/* POST with the header and the body in one byte stream, so the body starts
 * in the segment that carries the header (as browsers send small bodies). */
static void http_post(
    TcpPeerType *conn,
    uint16_t port,
    const char *path,
    const uint8_t *body,
    size_t body_len
)
{
    static uint8_t req[256U + FW_IMAGE_LEN];
    int hdr_len = snprintf(
        (char *)req,
        sizeof(req),
        "POST %s HTTP/1.1\r\nHost: can-sniffer.local\r\n"
        "Content-Length: %u\r\n\r\n",
        path,
        (unsigned)body_len
    );

    TEST_ASSERT_TRUE((hdr_len > 0) && ((size_t)hdr_len < 256U));
    TEST_ASSERT_TRUE(body_len <= FW_IMAGE_LEN);
    memcpy(&req[hdr_len], body, body_len);
    http_exchange(conn, port, (const char *)req, (size_t)hdr_len + body_len);
}

/* The received byte stream as a C string. */
static const char *response_text(TcpPeerType *conn)
{
    TEST_ASSERT_TRUE(conn->rx_len < sizeof(conn->rx));
    conn->rx[conn->rx_len] = 0U;
    return (const char *)conn->rx;
}

/* Status code from "HTTP/1.x NNN ...", 0 if the response has no status. */
static unsigned http_status(TcpPeerType *conn)
{
    unsigned minor = 0U;
    unsigned code  = 0U;

    if (sscanf(response_text(conn), "HTTP/1.%u %u ", &minor, &code) != 2)
    {
        return 0U;
    }
    return code;
}

static const char *http_body(TcpPeerType *conn, size_t *len)
{
    const char *text = response_text(conn);
    const char *body = strstr(text, "\r\n\r\n");

    TEST_ASSERT_NOT_NULL_MESSAGE(body, "no end of header");
    body += 4;
    *len = conn->rx_len - (size_t)(body - text);
    return body;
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
    EthAbs_Poll();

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
    EthAbs_Poll();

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
    EthAbs_Poll();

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

    EthAbs_Poll();
    TEST_ASSERT_EQUAL_UINT32(frames - RX_POLL_BUDGET, test_eth_rx_pending());
    TEST_ASSERT_EQUAL_UINT32(
        RX_POLL_BUDGET,
        count_tx(ETH_TYPE_ARP, ETH_ARP_OP_REPLY)
    );

    EthAbs_Poll();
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
        EthAbs_Poll();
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

/* ===== 6: DHCP ===== */

void test_DHCP_boot_sends_discover_from_device_mac(void)
{
    static uint8_t buf[FRAME_BUF_LEN];
    static const uint8_t Broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    EthFrameType frame;
    EthDhcpType dhcp;
    size_t len;

    /* The very first frame on the wire, before any poll. */
    len = test_eth_pop_tx_frame(buf, sizeof(buf));
    TEST_ASSERT_NOT_EQUAL(0U, len);
    TEST_ASSERT_TRUE(eth_frame_parse(buf, len, &frame));

    TEST_ASSERT_EQUAL_HEX8_ARRAY(Broadcast, frame.dst, 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(DeviceMac, frame.src, 6);
    TEST_ASSERT_EQUAL_HEX16(ETH_TYPE_IPV4, frame.type);
    TEST_ASSERT_EQUAL_UINT8(ETH_IP_PROTO_UDP, frame.ip.proto);
    TEST_ASSERT_EQUAL_HEX32(0U, frame.ip.src);
    TEST_ASSERT_EQUAL_HEX32(ETH_IP4(255, 255, 255, 255), frame.ip.dst);
    TEST_ASSERT_EQUAL_UINT16(ETH_DHCP_CLIENT_PORT, frame.udp.src_port);
    TEST_ASSERT_EQUAL_UINT16(ETH_DHCP_SERVER_PORT, frame.udp.dst_port);

    TEST_ASSERT_TRUE(eth_dhcp_parse(frame.udp.data, frame.udp.data_len, &dhcp));
    TEST_ASSERT_EQUAL_UINT8(1U, dhcp.op); /* BOOTREQUEST */
    TEST_ASSERT_EQUAL_UINT8(ETH_DHCP_DISCOVER, dhcp.msg_type);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(DeviceMac, dhcp.chaddr, 6);
}

/* MX_LWIP_Init() starts DHCP, then the first EthAbs_Poll() runs
 * DHCP_Process() in state DHCP_START (set by the first link check), which
 * restarts DHCP. An OFFER for the first DISCOVER is therefore ignored; with
 * a real server the address comes with the 2 s retry. Pins today's
 * behaviour. */
void test_DHCP_first_poll_restarts_discovery_with_new_xid(void)
{
    static uint8_t buf[FRAME_BUF_LEN];
    EthFrameType frame;
    EthDhcpType first;
    EthDhcpType second;

    TEST_ASSERT_TRUE(pop_dhcp_tx(buf, &frame, &first));
    TEST_ASSERT_EQUAL_UINT8(ETH_DHCP_DISCOVER, first.msg_type);

    EthAbs_Poll();

    TEST_ASSERT_TRUE(pop_dhcp_tx(buf, &frame, &second));
    TEST_ASSERT_EQUAL_UINT8(ETH_DHCP_DISCOVER, second.msg_type);
    TEST_ASSERT_NOT_EQUAL(first.xid, second.xid);

    /* An OFFER for the first transaction gets no REQUEST. */
    inject_dhcp_reply(ETH_DHCP_OFFER, first.xid);
    EthAbs_Poll();
    TEST_ASSERT_FALSE(pop_dhcp_tx(buf, &frame, &second));
}

void test_DHCP_offer_and_ack_assign_the_offered_address(void)
{
    static uint8_t buf[FRAME_BUF_LEN];
    EthFrameType frame;
    EthDhcpType discover;
    EthDhcpType request;

    /* The DISCOVER that counts is the one after the restart in the first
     * poll (see test above). */
    EthAbs_Poll();
    while (pop_dhcp_tx(buf, &frame, &discover))
    {
    }
    TEST_ASSERT_EQUAL_UINT8(ETH_DHCP_DISCOVER, discover.msg_type);

    inject_dhcp_reply(ETH_DHCP_OFFER, discover.xid);
    EthAbs_Poll();

    TEST_ASSERT_TRUE_MESSAGE(
        pop_dhcp_tx(buf, &frame, &request),
        "no DHCP REQUEST"
    );
    TEST_ASSERT_EQUAL_UINT8(ETH_DHCP_REQUEST, request.msg_type);
    TEST_ASSERT_EQUAL_HEX32(discover.xid, request.xid);
    TEST_ASSERT_EQUAL_HEX32(DHCP_LEASE_IP, request.requested_ip);
    TEST_ASSERT_EQUAL_HEX32(DHCP_SERVER_IP, request.server_id);

    inject_dhcp_reply(ETH_DHCP_ACK, discover.xid);

    /* lwIP probes the address with ARP before it binds it. */
    for (uint32_t t = 0U; (t < 5000U) && (device_ip() == 0U); t += POLL_STEP_MS)
    {
        poll_for(POLL_STEP_MS);
    }

    TEST_ASSERT_EQUAL_HEX32(DHCP_LEASE_IP, device_ip());
    TEST_ASSERT_EQUAL_HEX32(
        DHCP_NETMASK,
        lwip_ntohl(ip4_addr_get_u32(netif_ip4_netmask(&gnetif)))
    );
    TEST_ASSERT_EQUAL_HEX32(
        DHCP_SERVER_IP,
        lwip_ntohl(ip4_addr_get_u32(netif_ip4_gw(&gnetif)))
    );
}

/* DHCP_Process() gives up once lwIP has sent more than MAX_DHCP_TRIES (4)
 * DISCOVERs in the session restarted by the first poll. They go out 0, 2, 6,
 * 14 and 30 s after boot (backoff 2, 4, 8, 16 s); the fallback follows the
 * fifth within one 500 ms DHCP_Process() tick. */
void test_DHCP_without_server_falls_back_to_static_address(void)
{
    uint32_t start = test_eth_tick();

    bring_up_with_static_ip();

    TEST_ASSERT_UINT32_WITHIN(500U, 30250U, test_eth_tick() - start);
    TEST_ASSERT_EQUAL_HEX32(
        ETH_IP4(255, 255, 255, 0),
        lwip_ntohl(ip4_addr_get_u32(netif_ip4_netmask(&gnetif)))
    );
    TEST_ASSERT_EQUAL_HEX32(
        ETH_IP4(192, 168, 3, 1),
        lwip_ntohl(ip4_addr_get_u32(netif_ip4_gw(&gnetif)))
    );
}

/* ===== 7: RX pool exhaustion ===== */

/* RX_POOL has 24 buffers, 12 sit in the RX descriptors. Once lwIP holds the
 * other 12 plus one more, a descriptor cannot be refilled: RxAllocStatus
 * latches RX_ALLOC_ERROR and low_level_input() stops reading. Freeing a held
 * buffer (pbuf_free_custom) clears the latch and reception resumes. */
void test_rx_stops_on_exhausted_pool_and_resumes_when_freed(void)
{
    static uint8_t frame[FRAME_BUF_LEN];
    const uint32_t held_max = RX_POOL_SIZE - ETH_RX_DESC_CNT + 1U;
    netif_input_fn real_input;
    uint32_t queued = 0U;
    size_t len;

    bring_up_with_static_ip();
    test_eth_clear_tx();
    len = eth_build_arp_request(frame, PeerMac, PEER_IP, DEVICE_IP);

    real_input   = gnetif.input;
    gnetif.input = hold_rx_input;

    /* Each frame is read and held until a descriptor cannot be refilled. */
    for (uint32_t i = 0U; i < held_max; i++)
    {
        inject(frame, len);
        EthAbs_Poll();
    }
    TEST_ASSERT_EQUAL_UINT32(held_max, HeldRxCount);
    TEST_ASSERT_EQUAL_UINT32(0U, memp_free_count(&memp_RX_POOL));

    /* Reception stops: frames stay in the ring until it is full. */
    while (test_eth_inject_frame(frame, len))
    {
        queued++;
        EthAbs_Poll();
    }
    TEST_ASSERT_EQUAL_UINT32(ETH_RX_DESC_CNT - 1U, queued);
    TEST_ASSERT_EQUAL_UINT32(queued, test_eth_rx_pending());
    TEST_ASSERT_EQUAL_UINT32(held_max, HeldRxCount);

    /* lwIP lets go of the buffers. */
    gnetif.input = real_input;
    for (uint32_t i = 0U; i < HeldRxCount; i++)
    {
        pbuf_free(HeldRx[i]);
    }

    for (uint32_t i = 0U; (i < 20U) && (test_eth_rx_pending() != 0U); i++)
    {
        EthAbs_Poll();
    }
    TEST_ASSERT_EQUAL_UINT32(0U, test_eth_rx_pending());
    TEST_ASSERT_EQUAL_UINT32(queued, count_tx(ETH_TYPE_ARP, ETH_ARP_OP_REPLY));
    TEST_ASSERT_EQUAL_UINT32(
        RX_POOL_SIZE - ETH_RX_DESC_CNT,
        memp_free_count(&memp_RX_POOL)
    );

    /* And new frames get through again. */
    inject(frame, len);
    EthAbs_Poll();
    TEST_ASSERT_EQUAL_UINT32(1U, count_tx(ETH_TYPE_ARP, ETH_ARP_OP_REPLY));
}

/* ===== 8: HTTP GET ===== */

void test_HTTP_GET_index_returns_the_page_from_fsdata(void)
{
    static TcpPeerType conn;
    struct fs_file file;

    bring_up_for_tcp();
    http_get(&conn, 50000U, "/index.html");

    /* fsdata holds the complete response, header included. */
    TEST_ASSERT_EQUAL(ERR_OK, fs_open(&file, "/index.html"));
    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_size_t((size_t)file.len, conn.rx_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(file.data, conn.rx, file.len);
    fs_close(&file);
}

void test_HTTP_GET_logger_status_returns_json_from_app_getters(void)
{
    static TcpPeerType conn;
    const char *body;
    size_t body_len;

    test_app_hooks.tracer_running     = 1U;
    test_app_hooks.canlog_frame_count = (5ULL << 32) | 7U;

    bring_up_for_tcp();
    http_get(&conn, 50001U, "/logger/status");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    body = http_body(&conn, &body_len);
    TEST_ASSERT_EQUAL(JSONSuccess, JSON_Validate(body, body_len));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"active\":true,"));
    TEST_ASSERT_NOT_NULL(
        strstr(body, "\"frames_total_hi\":5,\"frames_total_lo\":7,")
    );
}

/* ===== 9: CGI and settings ===== */

void test_CGI_GET_action_start_calls_the_action_hook(void)
{
    static TcpPeerType conn;

    bring_up_for_tcp();
    http_get(&conn, 50010U, "/cancontrol.cgi?action=Start");

    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.get_action_calls);
    TEST_ASSERT_EQUAL_UINT8(1U, test_app_hooks.last_action);
    /* The CGI answers with a redirect to can.shtml. */
    TEST_ASSERT_EQUAL_UINT(303U, http_status(&conn));
    TEST_ASSERT_NOT_NULL(
        strstr(response_text(&conn), "\r\nLocation: /can.shtml\r\n")
    );
}

void test_CGI_GET_action_format_calls_the_formatting_hook(void)
{
    static TcpPeerType conn;

    bring_up_for_tcp();
    http_get(
        &conn,
        50012U,
        "/cancontrol.cgi?action=Format&cluster_kb=64&file_size_mb=8"
        "&file_count=3"
    );

    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.request_formatting_calls);
    TEST_ASSERT_EQUAL_UINT32(64U * 1024U, test_app_hooks.last_cluster_size);
    TEST_ASSERT_EQUAL_UINT32(
        8U * 1024U * 1024U,
        test_app_hooks.last_log_file_size
    );
    TEST_ASSERT_EQUAL_UINT32(3U, test_app_hooks.last_log_file_count);
    TEST_ASSERT_EQUAL_UINT(303U, http_status(&conn));
    TEST_ASSERT_NOT_NULL(
        strstr(response_text(&conn), "\r\nLocation: /can.shtml\r\n")
    );
}

/* A command that does not fit into the Channel is refused visibly: the
 * redirect carries ?msg=busy and the command never reaches the application.
 * Format, the one command that is still an event. */
void test_CGI_GET_action_format_on_a_full_channel_redirects_with_busy(void)
{
    static TcpPeerType accepted;
    static TcpPeerType refused;

    bring_up_for_tcp();
    /* The application does not drain the Channel: each Format takes a slot. */
    tcp_peer_pause_app(true);
    for (uint32_t i = 0U; i < CHANNEL_SLOTS; i++)
    {
        http_get(
            &accepted,
            (uint16_t)(50040U + i),
            "/cancontrol.cgi?action=Format"
        );
        TEST_ASSERT_EQUAL_UINT(303U, http_status(&accepted));
        TEST_ASSERT_NOT_NULL(
            strstr(response_text(&accepted), "\r\nLocation: /can.shtml\r\n")
        );
    }

    http_get(&refused, 50050U, "/cancontrol.cgi?action=Format");

    TEST_ASSERT_EQUAL_UINT(303U, http_status(&refused));
    TEST_ASSERT_NOT_NULL(
        strstr(response_text(&refused), "\r\nLocation: /can.shtml?msg=busy\r\n")
    );

    /* Only the commands that fit arrive. */
    tcp_peer_pause_app(false);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS,
        test_app_hooks.request_formatting_calls
    );
}

void test_settings_POST_changes_app_settings_and_redirects(void)
{
    static TcpPeerType conn;
    static const char body[] =
        "baud1=500000&mode1=2&baud2=1000000&action=apply";

    bring_up_for_tcp();
    http_post(
        &conn,
        50011U,
        "/can.cgi",
        (const uint8_t *)body,
        sizeof(body) - 1U
    );

    TEST_ASSERT_EQUAL_UINT32(500000U, AppSettings.can1.baudrate);
    TEST_ASSERT_EQUAL_UINT8(FDCAN_MODE_2, AppSettings.can1.mode);
    TEST_ASSERT_EQUAL_UINT32(1000000U, AppSettings.can2.baudrate);
    TEST_ASSERT_EQUAL_UINT8(FDCAN_MODE_1, AppSettings.can2.mode);
    TEST_ASSERT_EQUAL_UINT8(1U, AppSettings.updated);
    /* The last pair has no trailing '&'; httpd_post_finished() flushes it. */
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.settings_apply_calls);

    TEST_ASSERT_EQUAL_UINT(303U, http_status(&conn));
    TEST_ASSERT_NOT_NULL(
        strstr(response_text(&conn), "\r\nLocation: /can.shtml\r\n")
    );
}

void test_settings_CGI_GET_changes_valid_settings_only(void)
{
    static TcpPeerType conn;

    bring_up_for_tcp();
    /* mode1=7 and baud2=125000 are not offered: they keep the old value. */
    http_get(
        &conn,
        50013U,
        "/can.cgi?baud1=1000000&mode1=7&baud2=125000&mode2=3"
    );

    TEST_ASSERT_EQUAL_UINT32(1000000U, AppSettings.can1.baudrate);
    TEST_ASSERT_EQUAL_UINT8(FDCAN_MODE_1, AppSettings.can1.mode);
    TEST_ASSERT_EQUAL_UINT32(250000U, AppSettings.can2.baudrate);
    TEST_ASSERT_EQUAL_UINT8(FDCAN_MODE_3, AppSettings.can2.mode);
    TEST_ASSERT_EQUAL_UINT8(1U, AppSettings.updated);
    /* No action=apply. */
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.settings_apply_calls);
    /* The CGI answers with a redirect to can.shtml. */
    TEST_ASSERT_EQUAL_UINT(303U, http_status(&conn));
    TEST_ASSERT_NOT_NULL(
        strstr(response_text(&conn), "\r\nLocation: /can.shtml\r\n")
    );
}

/* ===== 10: firmware POST ===== */

/* The image is larger than the device's TCP window, so the upload only
 * completes if httpd_post_receive_data() keeps reopening the window
 * (httpd_post_data_recved()). */
void test_firmware_POST_hands_all_bytes_to_ingest_in_order(void)
{
    static TcpPeerType conn;
    static uint8_t image[FW_IMAGE_LEN];
    uint32_t x = 0x12345678UL;

    for (size_t i = 0U; i < sizeof(image); i++)
    {
        x        = (x * 1103515245UL) + 12345UL;
        image[i] = (uint8_t)(x >> 16);
    }

    bring_up_for_tcp();
    http_post(&conn, 50020U, "/iap/upload", image, sizeof(image));

    TEST_ASSERT_TRUE_MESSAGE(
        conn.window_waits > 0U,
        "upload never filled the device's window"
    );
    /* Everything handed on: the window is open again. lwIP moves the
     * advertised right edge only in steps of at least one MSS (silly window
     * avoidance), so the tail of the last segment may not show yet. */
    TEST_ASSERT_TRUE(conn.snd_wnd > (DEVICE_TCP_WND - TCP_PEER_MSS));
    TEST_ASSERT_TRUE(conn.snd_wnd <= DEVICE_TCP_WND);

    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.ingest_begin_calls);
    TEST_ASSERT_EQUAL_UINT32(sizeof(image), test_app_hooks.ingest_content_size);
    TEST_ASSERT_EQUAL_size_t(sizeof(image), test_app_hooks.ingest_bytes);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(
        image,
        test_app_hooks.ingest_data,
        sizeof(image)
    );
    TEST_ASSERT_TRUE(test_app_hooks.ingest_push_calls > 1U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.ingest_finish_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.ingest_abort_calls);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.request_fw_verify_calls);
    TEST_ASSERT_EQUAL_UINT8(1U, HttpdPost_IsIapUploadReady());

    TEST_ASSERT_EQUAL_UINT(303U, http_status(&conn));
}

/* ===== 11: connection limit ===== */

/* MEMP_NUM_TCP_PCB is one more than MEMP_NUM_PARALLEL_HTTPD_CONNS (8): all
 * 8 connections are served in parallel. The 9th completes the handshake, but
 * httpd has no connection state left and resets it at once. */
void test_connection_beyond_the_httpd_limit_is_reset(void)
{
    static TcpPeerType conns[HTTPD_MAX_CONNS + 1U];
    static const char req[] = "GET /index.html HTTP/1.1\r\n\r\n";
    const uint32_t count    = HTTPD_MAX_CONNS + 1U;

    bring_up_for_tcp();

    for (uint32_t i = 0U; i < count; i++)
    {
        tcp_peer_syn(&conns[i], (uint16_t)(50100U + i));
    }
    tcp_peer_run(1000U);

    for (uint32_t i = 0U; i < HTTPD_MAX_CONNS; i++)
    {
        TEST_ASSERT_EQUAL_MESSAGE(
            TCP_PEER_ESTABLISHED,
            conns[i].state,
            "connection within the httpd limit"
        );
    }
    TEST_ASSERT_EQUAL_MESSAGE(
        TCP_PEER_RESET,
        conns[HTTPD_MAX_CONNS].state,
        "connection beyond the httpd limit"
    );

    /* The accepted connections are all open at once and served normally. */
    for (uint32_t i = 0U; i < HTTPD_MAX_CONNS; i++)
    {
        TEST_ASSERT_TRUE(tcp_peer_send(&conns[i], req, sizeof(req) - 1U));
    }
    for (uint32_t i = 0U; i < HTTPD_MAX_CONNS; i++)
    {
        TEST_ASSERT_TRUE(tcp_peer_wait_fin(&conns[i]));
        TEST_ASSERT_TRUE(tcp_peer_close(&conns[i]));
        TEST_ASSERT_EQUAL_UINT(200U, http_status(&conns[i]));
    }

    /* Once a connection is closed, a new attempt gets through. */
    http_get(&conns[HTTPD_MAX_CONNS], 50200U, "/index.html");
    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conns[HTTPD_MAX_CONNS]));
}

/* ===== 12: log download ===== */

/* Larger than the device's TCP window, so httpd reads the file in several
 * fs_read_custom() calls. */
#define LOG_FILE_LEN (20U * 1024U)

static void fill_log_file(uint8_t *data, size_t len)
{
    uint32_t x = 0x0BADF00DUL;

    for (size_t i = 0U; i < len; i++)
    {
        x       = (x * 1103515245UL) + 12345UL;
        data[i] = (uint8_t)(x >> 16);
    }
}

/* The log file on the card. Every log file is preallocated to
 * log_file_size, so the web side takes the size from the snapshot. */
static void install_log_file(uint8_t *data, uint32_t len)
{
    fill_log_file(data, len);
    test_app_hooks.log_file_data = data;
    test_app_hooks.log_file_len  = len;
    test_app_hooks.log_file_size = len;
    test_app_hooks.card_present  = 1U;
}

/* Sends a GET and lets the device take it; the answer is left to the test. */
static void http_get_start(TcpPeerType *conn, uint16_t port, const char *path)
{
    char req[96];
    int len = snprintf(
        req,
        sizeof(req),
        "GET %s HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n",
        path
    );
    bool connected;
    bool sent;

    TEST_ASSERT_TRUE((len > 0) && ((size_t)len < sizeof(req)));
    connected = tcp_peer_connect(conn, port);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(conn, req, (size_t)len);
    TEST_ASSERT_TRUE(sent);
    tcp_peer_run(100U);
}

/* Runs until the device has sent the whole file and closed. */
static void log_get_finish(TcpPeerType *conn, const uint8_t *data, size_t len)
{
    bool fin;
    bool closed;
    unsigned status;
    const char *body;
    size_t body_len;

    fin = tcp_peer_wait_fin(conn);
    TEST_ASSERT_TRUE(fin);
    closed = tcp_peer_close(conn);
    TEST_ASSERT_TRUE(closed);
    status = http_status(conn);
    TEST_ASSERT_EQUAL_UINT(200U, status);
    body = http_body(conn, &body_len);
    TEST_ASSERT_EQUAL_size_t(len, body_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(data, body, len);
}

void test_log_download_streams_the_file_byte_for_byte(void)
{
    static TcpPeerType conn;
    static uint8_t log_file[LOG_FILE_LEN];
    const char *body;
    size_t body_len;

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    http_get(&conn, 50300U, "/logs/CAN.LOG3");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    /* httpd adds Content-Length only for FS_FILE_FLAGS_HEADER_PERSISTENT,
     * which FsCustomLogs_OpenFile() does not set: the end of the file is the
     * end of the connection. */
    TEST_ASSERT_NULL(strstr(response_text(&conn), "Content-Length:"));
    body = http_body(&conn, &body_len);
    TEST_ASSERT_EQUAL_size_t(sizeof(log_file), body_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(log_file, body, sizeof(log_file));

    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_open_calls);
    TEST_ASSERT_EQUAL_STRING(
        "/logs/CAN.LOG3",
        test_app_hooks.log_file_open_name
    );
    TEST_ASSERT_TRUE(test_app_hooks.log_file_read_calls > 1U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_close_calls);
    TEST_ASSERT_EQUAL_UINT32(
        NET_CHUNK_DOWNLOAD_COUNT,
        NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD)
    );
}

/* The web side answers the open from the snapshot: a file beyond the
 * configured count, a missing card or a failed preallocation is a 404, and
 * the application is never asked. */
void test_log_download_of_a_missing_file_returns_404(void)
{
    static TcpPeerType beyond;
    static TcpPeerType no_card;
    static TcpPeerType no_prealloc;
    static uint8_t log_file[LOG_FILE_LEN];

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    http_get(&beyond, 50301U, "/logs/CAN.LOG64");
    TEST_ASSERT_EQUAL_UINT(404U, http_status(&beyond));

    test_app_hooks.card_present = 0U;
    tcp_peer_run(100U);
    http_get(&no_card, 50302U, "/logs/CAN.LOG3");
    TEST_ASSERT_EQUAL_UINT(404U, http_status(&no_card));

    test_app_hooks.card_present   = 1U;
    test_app_hooks.prealloc_error = 1U;
    tcp_peer_run(100U);
    http_get(&no_prealloc, 50303U, "/logs/CAN.LOG3");
    TEST_ASSERT_EQUAL_UINT(404U, http_status(&no_prealloc));

    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_open_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_read_calls);
}

/* A failing SD read ends the response: the client gets the bytes read so far,
 * then the connection closes. Without a Content-Length it cannot tell this
 * from a complete download. */
void test_log_download_read_error_ends_the_response_early(void)
{
    static TcpPeerType conn;
    static uint8_t log_file[LOG_FILE_LEN];
    const char *body;
    size_t body_len;

    install_log_file(log_file, sizeof(log_file));
    test_app_hooks.log_file_fail_at = sizeof(log_file) / 2U;

    bring_up_for_tcp();
    http_get(&conn, 50302U, "/logs/CAN.LOG3");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    body = http_body(&conn, &body_len);
    TEST_ASSERT_TRUE(body_len <= test_app_hooks.log_file_fail_at);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(log_file, body, body_len);

    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_close_calls);
    TEST_ASSERT_EQUAL_UINT32(
        NET_CHUNK_DOWNLOAD_COUNT,
        NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD)
    );
}

void test_logs_meta_and_config_render_values_from_the_app(void)
{
    static TcpPeerType meta;
    static TcpPeerType config;
    size_t body_len;

    test_app_hooks.canlog_head_index = 5U;
    test_app_hooks.canlog_tail_index = 2U;

    bring_up_for_tcp();
    http_get(&meta, 50303U, "/logs/meta");
    http_get(&config, 50304U, "/logs/config");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&meta));
    TEST_ASSERT_EQUAL_STRING(
        "{\"head\":5,\"tail\":2,\"capacity\":64,\"latest\":\"CAN.LOG4\","
        "\"file_size\":\"4194304\"}",
        http_body(&meta, &body_len)
    );
    TEST_ASSERT_EQUAL_UINT(200U, http_status(&config));
    TEST_ASSERT_EQUAL_STRING(
        "{\"cluster_size\":32768,\"log_file_size\":4194304,"
        "\"log_file_count\":64}",
        http_body(&config, &body_len)
    );
    /* Rendered routes never touch the log file. */
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_open_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_close_calls);
}

/* ===== 13: IAP pages ===== */

void test_iap_status_reports_the_verify_state(void)
{
    static TcpPeerType conn;
    const char *body;
    size_t body_len;

    test_app_hooks.tracer_running      = 0U;
    test_app_hooks.fw_verify_state     = 2U; /* verifying */
    test_app_hooks.fw_verify_processed = 100U;
    test_app_hooks.fw_verify_total     = 400U;

    bring_up_for_tcp();
    http_get(&conn, 50310U, "/iap/status");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    body = http_body(&conn, &body_len);
    TEST_ASSERT_EQUAL(JSONSuccess, JSON_Validate(body, body_len));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"logger_active\":false,"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"upload_state\":\"idle\","));
    TEST_ASSERT_NOT_NULL(strstr(
        body,
        "\"verify_state\":\"in_progress\",\"verify_processed\":100,"
        "\"verify_total\":400,\"verified\":false,\"apply_ready\":false,"
    ));
}

void test_iap_prepare_is_refused_while_the_logger_runs(void)
{
    static TcpPeerType conn;
    size_t body_len;

    test_app_hooks.tracer_running = 1U;

    bring_up_for_tcp();
    http_get(&conn, 50311U, "/iap/prepare");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_STRING(
        "{\"ok\":false,\"reason\":\"logger_running\"}",
        http_body(&conn, &body_len)
    );
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.prepare_fw_upload_calls);
}

void test_iap_prepare_erases_the_slot_when_the_logger_is_stopped(void)
{
    static TcpPeerType conn;
    size_t body_len;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    http_get(&conn, 50312U, "/iap/prepare");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_STRING(
        "{\"ok\":true,\"reason\":\"slot_erased\"}",
        http_body(&conn, &body_len)
    );
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.prepare_fw_upload_calls);
}

void test_iap_apply_is_refused_for_an_unverified_image(void)
{
    static TcpPeerType conn;
    size_t body_len;

    test_app_hooks.tracer_running = 0U;
    test_app_hooks.fw_verified    = 0U;

    bring_up_for_tcp();
    http_get(&conn, 50313U, "/iap/apply");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_STRING(
        "{\"ok\":false,\"reason\":\"image_not_verified\"}",
        http_body(&conn, &body_len)
    );
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.request_fw_apply_calls);
}

void test_iap_apply_requests_a_reboot_for_a_verified_image(void)
{
    static TcpPeerType conn;
    size_t body_len;

    test_app_hooks.tracer_running = 0U;
    test_app_hooks.fw_verified    = 1U;

    bring_up_for_tcp();
    http_get(&conn, 50314U, "/iap/apply");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_STRING(
        "{\"ok\":true,\"reason\":\"reboot_requested\"}",
        http_body(&conn, &body_len)
    );
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.request_fw_apply_calls);
}

/* Blocking table, prepare and apply rows: the web side refuses from the
 * snapshot before the application is asked. */

/* The answer of a prepare or apply that must be refused without work. */
static void
assert_iap_refused(uint16_t port, const char *path, const char *expected_body)
{
    static TcpPeerType conn;
    size_t body_len;

    bring_up_for_tcp();
    http_get(&conn, port, path);

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_STRING(expected_body, http_body(&conn, &body_len));
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.prepare_fw_upload_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.request_fw_apply_calls);
}

/* Today the erase itself refuses an active write, as prepare_failed. */
void test_iap_prepare_is_refused_while_an_upload_writes_the_slot(void)
{
    test_app_hooks.fw_write_active = 1U;

    assert_iap_refused(
        50315U,
        "/iap/prepare",
        "{\"ok\":false,\"reason\":\"upload_running\"}"
    );
}

/* Today the erase silently resets a running verify. */
void test_iap_prepare_is_refused_while_an_image_is_verified(void)
{
    test_app_hooks.fw_verify_state = 1U; /* pending */

    assert_iap_refused(
        50316U,
        "/iap/prepare",
        "{\"ok\":false,\"reason\":\"verify_running\"}"
    );
}

void test_iap_apply_is_refused_while_the_logger_runs(void)
{
    test_app_hooks.tracer_running = 1U;
    test_app_hooks.fw_verified    = 1U;

    assert_iap_refused(
        50317U,
        "/iap/apply",
        "{\"ok\":false,\"reason\":\"logger_running\"}"
    );
}

/* A verified image that is verified again (a new verify after an upload). */
void test_iap_apply_is_refused_while_an_image_is_verified(void)
{
    test_app_hooks.fw_verified     = 1U;
    test_app_hooks.fw_verify_state = 2U; /* verifying */

    assert_iap_refused(
        50318U,
        "/iap/apply",
        "{\"ok\":false,\"reason\":\"verify_running\"}"
    );
}

void test_iap_apply_is_refused_while_an_upload_writes_the_slot(void)
{
    test_app_hooks.fw_verified     = 1U;
    test_app_hooks.fw_write_active = 1U;

    assert_iap_refused(
        50319U,
        "/iap/apply",
        "{\"ok\":false,\"reason\":\"upload_running\"}"
    );
}

/* ===== 14: asynchronous completion ===== */

/* The flash erase behind /iap/prepare takes seconds. The request goes to the
 * application at open; the connection waits without a byte sent, httpd does
 * not time it out, other connections are served meanwhile, and the page is
 * rendered when the reply arrives. */
void test_iap_prepare_waits_for_a_late_reply_and_others_are_served(void)
{
    static TcpPeerType prepare;
    static TcpPeerType status;
    static const char req[] =
        "GET /iap/prepare HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n";
    size_t body_len;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    TEST_ASSERT_TRUE(tcp_peer_connect(&prepare, 50400U));
    TEST_ASSERT_TRUE(tcp_peer_send(&prepare, req, sizeof(req) - 1U));
    tcp_peer_run(20000U);

    TEST_ASSERT_EQUAL(TCP_PEER_ESTABLISHED, prepare.state);
    TEST_ASSERT_FALSE(prepare.fin_received);
    TEST_ASSERT_EQUAL_size_t(0U, prepare.rx_len);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.prepare_fw_upload_calls);

    http_get(&status, 50401U, "/logger/status");
    TEST_ASSERT_EQUAL_UINT(200U, http_status(&status));

    tcp_peer_pause_app(false);
    TEST_ASSERT_TRUE(tcp_peer_wait_fin(&prepare));
    TEST_ASSERT_TRUE(tcp_peer_close(&prepare));

    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.prepare_fw_upload_calls);
    TEST_ASSERT_EQUAL_UINT(200U, http_status(&prepare));
    TEST_ASSERT_EQUAL_STRING(
        "{\"ok\":true,\"reason\":\"slot_erased\"}",
        http_body(&prepare, &body_len)
    );
}

/* Reads run ahead of httpd, one per download chunk, so the application can
 * fill one while httpd sends another. */
void test_log_download_reads_ahead_into_every_chunk(void)
{
    static TcpPeerType conn;
    static uint8_t log_file[LOG_FILE_LEN];

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    http_get_start(&conn, 50400U, "/logs/CAN.LOG3");
    TEST_ASSERT_EQUAL_UINT32(0U, NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD));
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_read_calls);

    tcp_peer_pause_app(false);
    log_get_finish(&conn, log_file, sizeof(log_file));
}

/* The client gives up while its reads are with the application: they still
 * run, before the close, and their late replies bring the chunks back, so the
 * next download has all of them. */
void test_log_download_closed_by_the_client_frees_its_chunks(void)
{
    static TcpPeerType first;
    static TcpPeerType second;
    static uint8_t log_file[LOG_FILE_LEN];
    bool closed;

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    http_get_start(&first, 50410U, "/logs/CAN.LOG3");
    closed = tcp_peer_close(&first);
    TEST_ASSERT_TRUE(closed);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(0U, NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD));

    tcp_peer_pause_app(false);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(
        NET_CHUNK_DOWNLOAD_COUNT,
        test_app_hooks.log_file_read_calls
    );
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_close_calls);
    TEST_ASSERT_EQUAL_UINT32(
        NET_CHUNK_DOWNLOAD_COUNT,
        NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD)
    );

    http_get_start(&second, 50411U, "/logs/CAN.LOG4");
    log_get_finish(&second, log_file, sizeof(log_file));
}

static void fill_channel_with_formats(uint16_t first_port);

/* Reads that wait for room in the Channel are taken back when the client
 * gives up: never sent, their chunks free at once. */
void test_log_download_closed_while_its_reads_wait_never_sends_them(void)
{
    static TcpPeerType conn;
    static uint8_t log_file[LOG_FILE_LEN];
    bool closed;

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50420U);
    http_get_start(&conn, 50430U, "/logs/CAN.LOG3");
    TEST_ASSERT_EQUAL_UINT32(0U, NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD));

    closed = tcp_peer_close(&conn);
    TEST_ASSERT_TRUE(closed);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(
        NET_CHUNK_DOWNLOAD_COUNT,
        NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD)
    );

    tcp_peer_pause_app(false);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_open_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.log_file_read_calls);
}

/* A download is a session. The close of the second download has to wait for
 * the reply to the first one's, so the third download's reads go out before
 * it. The application has switched to the third file by then and must not
 * close it for the second. */
void test_log_download_is_not_closed_by_the_close_of_an_earlier_one(void)
{
    static TcpPeerType first;
    static TcpPeerType second;
    static TcpPeerType third;
    static uint8_t log_file[LOG_FILE_LEN];
    bool closed;

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50440U);

    http_get_start(&first, 50450U, "/logs/CAN.LOG3");
    closed = tcp_peer_close(&first);
    TEST_ASSERT_TRUE(closed);
    tcp_peer_run(100U);

    http_get_start(&second, 50451U, "/logs/CAN.LOG4");
    closed = tcp_peer_close(&second);
    TEST_ASSERT_TRUE(closed);
    tcp_peer_run(100U);

    http_get_start(&third, 50452U, "/logs/CAN.LOG5");
    tcp_peer_pause_app(false);
    log_get_finish(&third, log_file, sizeof(log_file));

    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_open_calls);
    TEST_ASSERT_EQUAL_STRING(
        "/logs/CAN.LOG5",
        test_app_hooks.log_file_open_name
    );
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_close_calls);
}

/* The close of a download that ends while the previous close is still out
 * waits for that close's reply and goes out then: the file of the second
 * download is closed too. */
void test_log_download_close_waits_for_the_previous_one(void)
{
    static TcpPeerType first;
    static TcpPeerType second;
    static uint8_t log_file[LOG_FILE_LEN];
    static const char req[] =
        "GET /logs/CAN.LOG3 HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n";
    bool connected;
    bool sent;
    bool fin;
    bool closed;

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    connected = tcp_peer_connect(&first, 50470U);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(&first, req, sizeof(req) - 1U);
    TEST_ASSERT_TRUE(sent);
    /* One loop pass at a time, until the application has handled the first
     * close: the web side drains its reply only in the next pass. */
    for (uint32_t t = 0U;
         (t < 5000U) && (0U == test_app_hooks.log_file_close_calls);
         t++)
    {
        tcp_peer_run(1U);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_close_calls);
    tcp_peer_pause_net(true);
    fin = tcp_peer_wait_fin(&first);
    TEST_ASSERT_TRUE(fin);
    closed = tcp_peer_close(&first);
    TEST_ASSERT_TRUE(closed);

    http_get_start(&second, 50471U, "/logs/CAN.LOG4");
    closed = tcp_peer_close(&second);
    TEST_ASSERT_TRUE(closed);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(2U, test_app_hooks.log_file_open_calls);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.log_file_close_calls);

    tcp_peer_pause_net(false);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(2U, test_app_hooks.log_file_close_calls);
    TEST_ASSERT_EQUAL_UINT8(0U, test_app_hooks.log_file_is_open);
    TEST_ASSERT_EQUAL_UINT32(
        NET_CHUNK_DOWNLOAD_COUNT,
        NetChunk_FreeCount(NET_CHUNK_POOL_DOWNLOAD)
    );
}

/* One download at a time: a second one answers 503 busy and the first
 * goes on. */
void test_log_download_while_one_runs_answers_503_busy(void)
{
    static TcpPeerType first;
    static TcpPeerType second;
    static uint8_t log_file[LOG_FILE_LEN];

    install_log_file(log_file, sizeof(log_file));

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    http_get_start(&first, 50460U, "/logs/CAN.LOG3");
    http_get(&second, 50461U, "/logs/CAN.LOG4");
    TEST_ASSERT_EQUAL_UINT(503U, http_status(&second));

    tcp_peer_pause_app(false);
    log_get_finish(&first, log_file, sizeof(log_file));
}

/* Requests with replies: /iap/prepare is sent as NET_REQ_FW_PREPARE and its
 * connection waits for the reply. */

#define PREPARE_SLOT_ERASED    "{\"ok\":true,\"reason\":\"slot_erased\"}"
#define PREPARE_LOGGER_RUNNING "{\"ok\":false,\"reason\":\"logger_running\"}"

/* Opens /iap/prepare and sends the request; the answer is left to the test. */
static void prepare_start(TcpPeerType *conn, uint16_t port)
{
    static const char req[] =
        "GET /iap/prepare HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n";
    bool connected;
    bool sent;

    connected = tcp_peer_connect(conn, port);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(conn, req, sizeof(req) - 1U);
    TEST_ASSERT_TRUE(sent);
    tcp_peer_run(100U);
}

/* Closes the connection while its answer is still out. */
static void prepare_abort(TcpPeerType *conn)
{
    bool closed = tcp_peer_close(conn);

    TEST_ASSERT_TRUE(closed);
}

/* Runs until the device has answered, closes, and checks the answer. */
static void prepare_finish(TcpPeerType *conn, const char *expected_body)
{
    bool fin;
    bool closed;
    unsigned status;
    const char *body;
    size_t body_len;

    fin = tcp_peer_wait_fin(conn);
    TEST_ASSERT_TRUE(fin);
    closed = tcp_peer_close(conn);
    TEST_ASSERT_TRUE(closed);
    status = http_status(conn);
    TEST_ASSERT_EQUAL_UINT(200U, status);
    body = http_body(conn, &body_len);
    TEST_ASSERT_EQUAL_STRING(expected_body, body);
}

/* Fills the net -> app Channel while the application is paused. Format: the
 * one command that is still an event, so each takes a slot (a request that
 * does not fit would wait instead). */
static void fill_channel_with_formats(uint16_t first_port)
{
    static TcpPeerType conn;

    for (uint32_t i = 0U; i < CHANNEL_SLOTS; i++)
    {
        unsigned status;
        const char *text;
        const char *location;

        http_get(
            &conn,
            (uint16_t)(first_port + i),
            "/cancontrol.cgi?action=Format"
        );
        status = http_status(&conn);
        TEST_ASSERT_EQUAL_UINT(303U, status);
        text     = response_text(&conn);
        location = strstr(text, "\r\nLocation: /can.shtml\r\n");
        TEST_ASSERT_NOT_NULL(location);
    }
}

/* A request that does not fit waits, bound to its connection, instead of
 * being lost. */
void test_iap_prepare_on_a_full_channel_is_sent_once_there_is_room(void)
{
    static TcpPeerType prepare;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50500U);
    prepare_start(&prepare, 50510U);
    tcp_peer_run(1000U);
    TEST_ASSERT_FALSE(prepare.fin_received);
    TEST_ASSERT_EQUAL_size_t(0U, prepare.rx_len);

    tcp_peer_pause_app(false);
    prepare_finish(&prepare, PREPARE_SLOT_ERASED);
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS,
        test_app_hooks.request_formatting_calls
    );
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.prepare_fw_upload_calls);
}

/* Requests leave in the order they were sent: a start sent once there is room
 * again, before the waiting prepare has gone out, does not overtake it, or
 * the prepare would find the logger starting. */
void test_requests_waiting_for_room_leave_in_the_order_they_were_sent(void)
{
    static TcpPeerType prepare;
    static TcpPeerType start;
    bool fin;
    const char *text;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50520U);
    prepare_start(&prepare, 50530U);

    /* The application makes room; the prepare still waits, since the web
     * side sends waiting requests in EthAppPortNet_Process(). */
    tcp_peer_pause_net(true);
    tcp_peer_pause_app(false);
    tcp_peer_run(100U);
    http_get_start(&start, 50531U, "/cancontrol.cgi?action=Start");

    tcp_peer_pause_net(false);
    prepare_finish(&prepare, PREPARE_SLOT_ERASED);
    fin = tcp_peer_wait_fin(&start);
    TEST_ASSERT_TRUE(fin);
    TEST_ASSERT_EQUAL_UINT(303U, http_status(&start));
    text = response_text(&start);
    TEST_ASSERT_NOT_NULL(strstr(text, "\r\nLocation: /can.shtml\r\n"));
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.get_action_calls);
}

void test_iap_prepare_while_one_is_in_flight_answers_503_busy(void)
{
    static TcpPeerType first;
    static TcpPeerType second;
    unsigned status;
    const char *text;
    const char *retry_after;
    const char *body;
    size_t body_len;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    prepare_start(&first, 50520U);
    http_get(&second, 50521U, "/iap/prepare");

    status = http_status(&second);
    TEST_ASSERT_EQUAL_UINT(503U, status);
    text        = response_text(&second);
    retry_after = strstr(text, "\r\nRetry-After: 2\r\n");
    TEST_ASSERT_NOT_NULL(retry_after);
    body = http_body(&second, &body_len);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"reason\":\"busy\"}", body);

    tcp_peer_pause_app(false);
    prepare_finish(&first, PREPARE_SLOT_ERASED);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.prepare_fw_upload_calls);
}

/* A's erase fails and A closes before its reply is drained; B is sent
 * meanwhile. A's late reply must be dropped by its id. */
void test_iap_prepare_reply_of_a_closed_request_does_not_complete_the_next(void)
{
    static TcpPeerType a;
    static TcpPeerType b;

    test_app_hooks.tracer_running           = 0U;
    test_app_hooks.prepare_fw_upload_result = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_net(true);
    prepare_start(&a, 50530U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.prepare_fw_upload_calls);
    prepare_abort(&a);

    test_app_hooks.prepare_fw_upload_result = 1U;
    prepare_start(&b, 50531U);
    TEST_ASSERT_EQUAL_UINT32(2U, test_app_hooks.prepare_fw_upload_calls);

    tcp_peer_pause_net(false);
    prepare_finish(&b, PREPARE_SLOT_ERASED);
}

/* The request lives as long as its connection (D10). */
void test_iap_prepare_closed_while_waiting_to_be_sent_is_never_sent(void)
{
    static TcpPeerType prepare;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50540U);
    prepare_start(&prepare, 50550U);
    prepare_abort(&prepare);

    tcp_peer_pause_app(false);
    tcp_peer_run(1000U);
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS,
        test_app_hooks.request_formatting_calls
    );
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.prepare_fw_upload_calls);
}

/* Replies cannot be lost: while as many requests wait for their reply as the
 * reply ring holds (here: their owners are gone, the replies not drained),
 * the next request waits for a credit; sent, its reply would find no room. */
void test_iap_prepare_waits_for_a_reply_credit(void)
{
    static TcpPeerType closed;
    static TcpPeerType waiting;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_net(true);
    for (uint32_t i = 0U; i < CHANNEL_SLOTS; i++)
    {
        prepare_start(&closed, (uint16_t)(50560U + i));
        prepare_abort(&closed);
    }
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS,
        test_app_hooks.prepare_fw_upload_calls
    );

    prepare_start(&waiting, 50570U);
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS,
        test_app_hooks.prepare_fw_upload_calls
    );

    tcp_peer_pause_net(false);
    prepare_finish(&waiting, PREPARE_SLOT_ERASED);
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS + 1U,
        test_app_hooks.prepare_fw_upload_calls
    );
}

/* The application has the final say: the logger starts after the web side
 * checked the snapshot, so only the application's check can refuse. */
void test_iap_prepare_is_refused_by_the_app_when_logging_starts_after_the_check(
    void
)
{
    static TcpPeerType prepare;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    prepare_start(&prepare, 50580U);
    test_app_hooks.tracer_running = 1U;

    tcp_peer_pause_app(false);
    prepare_finish(&prepare, PREPARE_LOGGER_RUNNING);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.prepare_fw_upload_calls);
}

/* An accepted start counts as logging at once (D13), before the tracer runs:
 * Core0Task0 starts it a few polls later. */
void test_iap_prepare_right_after_an_accepted_start_is_refused(void)
{
    static TcpPeerType start;
    static TcpPeerType prepare;
    unsigned status;
    const char *body;
    size_t body_len;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    http_get(&start, 50590U, "/cancontrol.cgi?action=Start");
    status = http_status(&start);
    TEST_ASSERT_EQUAL_UINT(303U, status);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.get_action_calls);

    http_get(&prepare, 50591U, "/iap/prepare");
    status = http_status(&prepare);
    TEST_ASSERT_EQUAL_UINT(200U, status);
    body = http_body(&prepare, &body_len);
    TEST_ASSERT_EQUAL_STRING(PREPARE_LOGGER_RUNNING, body);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.prepare_fw_upload_calls);
}

/* /iap/apply is a request too: the application checks the jobs and the
 * image, and reboots only after the response has gone out. */

#define UPLOAD_LEN        (4U * 1024U)
#define UPLOAD_FIRST_PART 1024U

static uint8_t UploadImage[UPLOAD_LEN];

#define APPLY_REBOOT_REQUESTED "{\"ok\":true,\"reason\":\"reboot_requested\"}"
#define APPLY_LOGGER_RUNNING   "{\"ok\":false,\"reason\":\"logger_running\"}"

/* Opens a deferred IAP route and sends the request; the answer is left to the
 * test. */
static void
iap_request_start(TcpPeerType *conn, uint16_t port, const char *path)
{
    char req[96];
    int len;
    bool connected;
    bool sent;

    len = snprintf(
        req,
        sizeof(req),
        "GET %s HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n",
        path
    );
    TEST_ASSERT_TRUE((len > 0) && ((size_t)len < sizeof(req)));
    connected = tcp_peer_connect(conn, port);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(conn, req, (size_t)len);
    TEST_ASSERT_TRUE(sent);
    tcp_peer_run(100U);
}

void test_iap_apply_is_refused_by_the_app_when_logging_starts_after_the_check(
    void
)
{
    static TcpPeerType apply;

    test_app_hooks.tracer_running = 0U;
    test_app_hooks.fw_verified    = 1U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    iap_request_start(&apply, 50600U, "/iap/apply");
    test_app_hooks.tracer_running = 1U;

    tcp_peer_pause_app(false);
    prepare_finish(&apply, APPLY_LOGGER_RUNNING);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.request_fw_apply_calls);
}

/* One loop pass at a time, in Core0Task0's order: when the reboot is
 * requested, the whole response is already on the wire. */
void test_iap_apply_response_is_out_before_the_reboot_is_requested(void)
{
    static const char req[] =
        "GET /iap/apply HTTP/1.1\r\nHost: can-sniffer.local\r\n\r\n";
    static TcpPeerType apply;
    bool connected;
    bool sent;
    bool fin;
    const char *text;
    const char *body;

    test_app_hooks.tracer_running = 0U;
    test_app_hooks.fw_verified    = 1U;

    bring_up_for_tcp();
    connected = tcp_peer_connect(&apply, 50601U);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(&apply, req, sizeof(req) - 1U);
    TEST_ASSERT_TRUE(sent);

    for (uint32_t i = 0U;
         (i < 100U) && (0U == test_app_hooks.request_fw_apply_calls);
         i++)
    {
        tcp_peer_run(TCP_PEER_STEP_MS);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.request_fw_apply_calls);
    text = response_text(&apply);
    body = strstr(text, APPLY_REBOOT_REQUESTED);
    TEST_ASSERT_NOT_NULL(body);

    fin = tcp_peer_wait_fin(&apply);
    TEST_ASSERT_TRUE(fin);
}

/* The uploaded image stays ready until an apply is accepted. */
void test_iap_apply_clears_the_upload_only_when_accepted(void)
{
    static TcpPeerType upload;
    static TcpPeerType apply;
    uint8_t ready;

    test_app_hooks.tracer_running = 0U;
    test_app_hooks.fw_verified    = 0U;

    bring_up_for_tcp();
    http_post(&upload, 50602U, "/iap/upload", UploadImage, UPLOAD_LEN);
    ready = HttpdPost_IsIapUploadReady();
    TEST_ASSERT_EQUAL_UINT8(1U, ready);

    iap_request_start(&apply, 50603U, "/iap/apply");
    prepare_finish(&apply, "{\"ok\":false,\"reason\":\"image_not_verified\"}");
    ready = HttpdPost_IsIapUploadReady();
    TEST_ASSERT_EQUAL_UINT8(1U, ready);

    test_app_hooks.fw_verified = 1U;
    iap_request_start(&apply, 50604U, "/iap/apply");
    prepare_finish(&apply, APPLY_REBOOT_REQUESTED);
    ready = HttpdPost_IsIapUploadReady();
    TEST_ASSERT_EQUAL_UINT8(0U, ready);
}

/* The upload owns the verify reset and the verify; it is reset - write -
 * verify, and a refusal shows in /iap/status. */

/* Sends the header and the first part of the image: the upload has begun. */
static void upload_start(TcpPeerType *conn, uint16_t port)
{
    char hdr[128];
    int hdr_len;
    bool connected;
    bool sent;

    hdr_len = snprintf(
        hdr,
        sizeof(hdr),
        "POST /iap/upload HTTP/1.1\r\nHost: can-sniffer.local\r\n"
        "Content-Length: %u\r\n\r\n",
        (unsigned)UPLOAD_LEN
    );
    TEST_ASSERT_TRUE((hdr_len > 0) && ((size_t)hdr_len < sizeof(hdr)));
    connected = tcp_peer_connect(conn, port);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(conn, hdr, (size_t)hdr_len);
    TEST_ASSERT_TRUE(sent);
    sent = tcp_peer_send(conn, UploadImage, UPLOAD_FIRST_PART);
    TEST_ASSERT_TRUE(sent);
    tcp_peer_run(100U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.ingest_begin_calls);
}

/* Sends the rest of the image; the POST is answered without waiting for the
 * verify. */
static void upload_finish(TcpPeerType *conn)
{
    bool sent;
    bool fin;
    bool closed;
    unsigned status;

    sent = tcp_peer_send(
        conn,
        &UploadImage[UPLOAD_FIRST_PART],
        UPLOAD_LEN - UPLOAD_FIRST_PART
    );
    TEST_ASSERT_TRUE(sent);
    fin = tcp_peer_wait_fin(conn);
    TEST_ASSERT_TRUE(fin);
    closed = tcp_peer_close(conn);
    TEST_ASSERT_TRUE(closed);
    status = http_status(conn);
    TEST_ASSERT_EQUAL_UINT(303U, status);
}

/* The upload state and error reason in /iap/status. */
static void assert_upload_status(
    uint16_t port,
    const char *upload_state,
    const char *error_reason
)
{
    static TcpPeerType conn;
    char expected[64];
    const char *body;
    const char *found;
    size_t body_len;
    int len;

    http_get(&conn, port, "/iap/status");
    body = http_body(&conn, &body_len);

    len = snprintf(
        expected,
        sizeof(expected),
        "\"upload_state\":\"%s\",",
        upload_state
    );
    TEST_ASSERT_TRUE((len > 0) && ((size_t)len < sizeof(expected)));
    found = strstr(body, expected);
    TEST_ASSERT_NOT_NULL_MESSAGE(found, body);

    len = snprintf(
        expected,
        sizeof(expected),
        "\"error_reason\":\"%s\",",
        error_reason
    );
    TEST_ASSERT_TRUE((len > 0) && ((size_t)len < sizeof(expected)));
    found = strstr(body, expected);
    TEST_ASSERT_NOT_NULL_MESSAGE(found, body);
}

/* A start is always taken while an upload runs (until it is a request), so
 * the verify is the one refused. */
void test_firmware_upload_verify_is_refused_while_the_logger_runs(void)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    upload_start(&upload, 50610U);
    test_app_hooks.tracer_running = 1U;
    tcp_peer_run(100U);
    upload_finish(&upload);

    assert_upload_status(50611U, "error", "logger_running");
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.request_fw_verify_calls);
}

/* No second verify while one runs: Iap would restart it. */
void test_firmware_upload_verify_is_refused_while_an_image_is_verified(void)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    upload_start(&upload, 50612U);
    test_app_hooks.fw_verify_state = 2U; /* verifying */
    tcp_peer_run(100U);
    upload_finish(&upload);

    assert_upload_status(50613U, "error", "verify_running");
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.request_fw_verify_calls);
}

/* After the upload nothing can overtake the verify any more, so it waits for
 * room instead of failing an upload that is complete. */
void test_firmware_upload_verify_on_a_full_channel_is_sent_once_there_is_room(
    void
)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    upload_start(&upload, 50640U);
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50641U);
    upload_finish(&upload);
    assert_upload_status(50649U, "ready", "none");

    tcp_peer_pause_app(false);
    tcp_peer_run(1000U);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.request_fw_verify_calls);
    assert_upload_status(50650U, "ready", "none");
}

/* The verify reset must be in the Channel before anything is written; one
 * that does not fit is taken back, never sent later. */
void test_firmware_upload_on_a_full_channel_is_refused_before_it_begins(void)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    fill_channel_with_formats(50620U);
    http_post(&upload, 50628U, "/iap/upload", UploadImage, UPLOAD_LEN);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.ingest_begin_calls);
    assert_upload_status(50629U, "error", "busy");

    tcp_peer_pause_app(false);
    tcp_peer_run(1000U);
    TEST_ASSERT_EQUAL_UINT32(
        CHANNEL_SLOTS,
        test_app_hooks.request_formatting_calls
    );
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.reset_fw_verify_calls);
}

/* Without a prepare, the begin erases the slot: refused while logging,
 * already by the verify reset, so a verified image stays verified. */
void test_firmware_upload_is_refused_while_the_logger_runs(void)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 1U;

    bring_up_for_tcp();
    http_post(&upload, 50630U, "/iap/upload", UploadImage, UPLOAD_LEN);
    tcp_peer_run(100U);

    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.ingest_begin_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.ingest_abort_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.reset_fw_verify_calls);
    assert_upload_status(50631U, "error", "logger_running");
}

/* The logger starts after the web side checked: the application refuses the
 * verify reset, and the upload that has begun meanwhile writes nothing more
 * and is not verified. */
void test_firmware_upload_is_stopped_when_the_app_refuses_its_verify_reset(void)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    upload_start(&upload, 50632U);
    test_app_hooks.tracer_running = 1U;

    tcp_peer_pause_app(false);
    tcp_peer_run(100U);
    upload_finish(&upload);

    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.reset_fw_verify_calls);
    TEST_ASSERT_EQUAL_size_t(UPLOAD_FIRST_PART, test_app_hooks.ingest_bytes);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.ingest_abort_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.ingest_finish_calls);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.request_fw_verify_calls);
    assert_upload_status(50633U, "error", "logger_running");
}

/* The upload's requests are free again after their reply: a second upload is
 * reset and verified like the first. */
void test_firmware_upload_twice_verifies_both_images(void)
{
    static TcpPeerType upload;

    test_app_hooks.tracer_running = 0U;

    bring_up_for_tcp();
    http_post(&upload, 50651U, "/iap/upload", UploadImage, UPLOAD_LEN);
    http_post(&upload, 50652U, "/iap/upload", UploadImage, UPLOAD_LEN);

    TEST_ASSERT_EQUAL_UINT32(2U, test_app_hooks.ingest_begin_calls);
    TEST_ASSERT_EQUAL_UINT32(2U, test_app_hooks.reset_fw_verify_calls);
    TEST_ASSERT_EQUAL_UINT32(2U, test_app_hooks.request_fw_verify_calls);
    assert_upload_status(50653U, "ready", "none");
}

/* Start, stop and the CAN settings are requests too: the form route answers
 * once the application has replied, with the reason in ?msg= when refused. */

#define REDIRECT_PLAIN "\r\nLocation: /can.shtml\r\n"
#define REDIRECT_BUSY  "\r\nLocation: /can.shtml?msg=busy\r\n"
#define REDIRECT_LOGGER_RUNNING                                                \
    "\r\nLocation: /can.shtml?msg=logger_running\r\n"
#define REDIRECT_VERIFY_RUNNING                                                \
    "\r\nLocation: /can.shtml?msg=verify_running\r\n"
#define REDIRECT_UPLOAD_RUNNING                                                \
    "\r\nLocation: /can.shtml?msg=upload_running\r\n"

/* The answer of a form route: a 303 with this Location line. */
static void assert_form_redirect(TcpPeerType *conn, const char *location)
{
    unsigned status;
    const char *text;
    const char *found;

    status = http_status(conn);
    TEST_ASSERT_EQUAL_UINT(303U, status);
    text  = response_text(conn);
    found = strstr(text, location);
    TEST_ASSERT_NOT_NULL_MESSAGE(found, text);
}

/* Runs until a form route has answered, closes, and checks the redirect. */
static void form_finish(TcpPeerType *conn, const char *location)
{
    bool fin;
    bool closed;

    fin = tcp_peer_wait_fin(conn);
    TEST_ASSERT_TRUE(fin);
    closed = tcp_peer_close(conn);
    TEST_ASSERT_TRUE(closed);
    assert_form_redirect(conn, location);
}

void test_log_start_is_refused_while_an_image_is_verified(void)
{
    static TcpPeerType start;

    test_app_hooks.fw_verify_state = 2U; /* verifying */

    bring_up_for_tcp();
    http_get(&start, 50700U, "/cancontrol.cgi?action=Start");

    assert_form_redirect(&start, REDIRECT_VERIFY_RUNNING);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.get_action_calls);
}

void test_log_start_is_refused_while_an_upload_writes_the_slot(void)
{
    static TcpPeerType start;

    test_app_hooks.fw_write_active = 1U;

    bring_up_for_tcp();
    http_get(&start, 50701U, "/cancontrol.cgi?action=Start");

    assert_form_redirect(&start, REDIRECT_UPLOAD_RUNNING);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.get_action_calls);
}

/* The application has the final say: the verify starts after the web side
 * checked the snapshot, so only the application's check can refuse. */
void test_log_start_is_refused_by_the_app_when_a_verify_starts_after_the_check(
    void
)
{
    static TcpPeerType start;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    iap_request_start(&start, 50702U, "/cancontrol.cgi?action=Start");
    test_app_hooks.fw_verify_state = 2U; /* verifying */

    tcp_peer_pause_app(false);
    form_finish(&start, REDIRECT_VERIFY_RUNNING);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.get_action_calls);
}

/* One start at a time: a second one while the first waits for its reply is
 * answered at once. */
void test_log_start_while_one_is_in_flight_redirects_with_busy(void)
{
    static TcpPeerType first;
    static TcpPeerType second;

    bring_up_for_tcp();
    tcp_peer_pause_app(true);
    iap_request_start(&first, 50703U, "/cancontrol.cgi?action=Start");
    http_get(&second, 50704U, "/cancontrol.cgi?action=Start");
    assert_form_redirect(&second, REDIRECT_BUSY);

    tcp_peer_pause_app(false);
    form_finish(&first, REDIRECT_PLAIN);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.get_action_calls);
    TEST_ASSERT_EQUAL_UINT8(1U, test_app_hooks.last_action);
}

/* Stopping is never refused (D13), not even while firmware work runs. */
void test_log_stop_is_accepted_while_an_image_is_verified(void)
{
    static TcpPeerType stop;

    test_app_hooks.fw_verify_state = 2U; /* verifying */

    bring_up_for_tcp();
    http_get(&stop, 50705U, "/cancontrol.cgi?action=Stop");

    assert_form_redirect(&stop, REDIRECT_PLAIN);
    TEST_ASSERT_EQUAL_UINT32(1U, test_app_hooks.get_action_calls);
    TEST_ASSERT_EQUAL_UINT8(0U, test_app_hooks.last_action);
}

/* A running logger is not reconfigured: no value changes, nothing is
 * applied. */
void test_settings_are_refused_while_the_logger_runs(void)
{
    static TcpPeerType conn;
    static const char body[] =
        "baud1=500000&mode1=2&baud2=1000000&action=apply";

    test_app_hooks.tracer_running = 1U;

    bring_up_for_tcp();
    http_post(
        &conn,
        50706U,
        "/can.cgi",
        (const uint8_t *)body,
        sizeof(body) - 1U
    );

    assert_form_redirect(&conn, REDIRECT_LOGGER_RUNNING);
    TEST_ASSERT_EQUAL_UINT32(250000U, AppSettings.can1.baudrate);
    TEST_ASSERT_EQUAL_UINT8(FDCAN_MODE_1, AppSettings.can1.mode);
    TEST_ASSERT_EQUAL_UINT32(250000U, AppSettings.can2.baudrate);
    TEST_ASSERT_EQUAL_UINT8(0U, AppSettings.updated);
    TEST_ASSERT_EQUAL_UINT32(0U, test_app_hooks.settings_apply_calls);
}

/* httpd also ends a POST closed mid-body through httpd_post_finished(), but
 * opens no response: the pairs received so far are not sent, now or by a
 * later request for the result route. */
void test_settings_POST_closed_mid_body_sends_no_settings(void)
{
    static TcpPeerType post;
    static TcpPeerType result;
    static const char hdr[]  = "POST /can.cgi HTTP/1.1\r\n"
                               "Host: can-sniffer.local\r\n"
                               "Content-Length: 64\r\n\r\n";
    static const char part[] = "baud1=500000&mode1=2&";
    bool connected;
    bool sent;
    bool closed;
    unsigned status;

    bring_up_for_tcp();
    connected = tcp_peer_connect(&post, 50707U);
    TEST_ASSERT_TRUE(connected);
    sent = tcp_peer_send(&post, hdr, sizeof(hdr) - 1U);
    TEST_ASSERT_TRUE(sent);
    sent = tcp_peer_send(&post, part, sizeof(part) - 1U);
    TEST_ASSERT_TRUE(sent);
    tcp_peer_run(100U);
    closed = tcp_peer_close(&post);
    TEST_ASSERT_TRUE(closed);
    tcp_peer_run(100U);

    http_get(&result, 50708U, "/result/settings");
    status = http_status(&result);
    TEST_ASSERT_EQUAL_UINT(404U, status);

    TEST_ASSERT_EQUAL_UINT32(250000U, AppSettings.can1.baudrate);
    TEST_ASSERT_EQUAL_UINT8(FDCAN_MODE_1, AppSettings.can1.mode);
    TEST_ASSERT_EQUAL_UINT8(0U, AppSettings.updated);
}

/* ===== 15: debug and error pages ===== */

void test_logger_debug_and_errors_render_the_app_values(void)
{
    static TcpPeerType debug;
    static TcpPeerType errors;
    size_t body_len;

    test_app_hooks.debug_can_rx_frames = (5ULL << 32) | 7U;
    test_app_hooks.error_total_count   = 3U;

    bring_up_for_tcp();
    http_get(&debug, 50428U, "/logger/debug");
    http_get(&errors, 50429U, "/logger/errors");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&debug));
    TEST_ASSERT_NOT_NULL(strstr(
        http_body(&debug, &body_len),
        "\"can_rx_frames_hi\":5,\"can_rx_frames_lo\":7,"
    ));
    TEST_ASSERT_EQUAL_UINT(200U, http_status(&errors));
    TEST_ASSERT_NOT_NULL(strstr(http_body(&errors, &body_len), "\"total\":3,"));
}

/* ===== 16: snapshot ===== */

static void wait_for_publish(void)
{
    uint32_t seq = NetMsg_SnapshotSeq();

    for (uint32_t t = 0U; (t < (2U * NET_MSG_SNAPSHOT_PERIOD_MS))
                          && (seq == NetMsg_SnapshotSeq());
         t++)
    {
        tcp_peer_run(1U);
    }

    TEST_ASSERT_NOT_EQUAL_UINT32(seq, NetMsg_SnapshotSeq());
}

void test_snapshot_publishes_state_at_once_and_counters_after_the_period(void)
{
    static TcpPeerType counter_stale;
    static TcpPeerType state_changed;
    static TcpPeerType counter_fresh;
    uint32_t start;
    size_t body_len;

    bring_up_for_tcp();

    wait_for_publish();
    start                             = test_eth_tick();
    test_app_hooks.canlog_frame_count = 7U;
    http_get(&counter_stale, 50420U, "/logger/status");
    TEST_ASSERT_TRUE((test_eth_tick() - start) < NET_MSG_SNAPSHOT_PERIOD_MS);
    TEST_ASSERT_NOT_NULL(
        strstr(http_body(&counter_stale, &body_len), "\"active\":false,")
    );
    TEST_ASSERT_NOT_NULL(
        strstr(http_body(&counter_stale, &body_len), "\"frames_total_lo\":0,")
    );

    wait_for_publish();
    start                         = test_eth_tick();
    test_app_hooks.tracer_running = 1U;
    http_get(&state_changed, 50421U, "/logger/status");
    TEST_ASSERT_TRUE((test_eth_tick() - start) < NET_MSG_SNAPSHOT_PERIOD_MS);
    TEST_ASSERT_NOT_NULL(
        strstr(http_body(&state_changed, &body_len), "\"active\":true,")
    );

    test_app_hooks.canlog_frame_count = 9U;
    tcp_peer_run(NET_MSG_SNAPSHOT_PERIOD_MS + 1U);
    http_get(&counter_fresh, 50422U, "/logger/status");
    TEST_ASSERT_NOT_NULL(
        strstr(http_body(&counter_fresh, &body_len), "\"frames_total_lo\":9,")
    );
}

/* Reading the buffer telemetry restarts its window, and a publish reads it.
 * Windows nobody saw must still reach the next /logger/status. */
void test_status_window_keeps_a_peak_of_a_snapshot_nobody_read(void)
{
    static TcpPeerType conn;
    const char *body;
    size_t body_len;

    bring_up_for_tcp();

    test_app_hooks.buffer_window.rb1_bytes_max_since_status         = 900U;
    test_app_hooks.buffer_window.sd_block_attempts_since_status     = 3U;
    test_app_hooks.buffer_window.sd_blocks_written_since_status     = 2U;
    test_app_hooks.buffer_window.sd_store_block_avg_since_status_us = 100U;
    wait_for_publish();

    test_app_hooks.buffer_window.rb1_bytes_max_since_status         = 100U;
    test_app_hooks.buffer_window.sd_block_attempts_since_status     = 1U;
    test_app_hooks.buffer_window.sd_blocks_written_since_status     = 2U;
    test_app_hooks.buffer_window.sd_store_block_avg_since_status_us = 200U;
    wait_for_publish();

    http_get(&conn, 50423U, "/logger/status");

    body = http_body(&conn, &body_len);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"rb1_bytes_max_since_status\":900,"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"sd_block_attempts_since_status\":4,"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"sd_blocks_written_since_status\":4,"));
    TEST_ASSERT_NOT_NULL(
        strstr(body, "\"sd_store_block_avg_since_status_us\":150,")
    );
}

void test_status_window_restarts_after_a_response(void)
{
    static TcpPeerType first;
    static TcpPeerType second;
    size_t body_len;

    bring_up_for_tcp();

    test_app_hooks.buffer_window.rb1_bytes_max_since_status = 900U;
    wait_for_publish();
    http_get(&first, 50424U, "/logger/status");
    TEST_ASSERT_NOT_NULL(strstr(
        http_body(&first, &body_len),
        "\"rb1_bytes_max_since_status\":900,"
    ));

    test_app_hooks.buffer_window.rb1_bytes_max_since_status = 500U;
    wait_for_publish();
    http_get(&second, 50425U, "/logger/status");
    TEST_ASSERT_NOT_NULL(strstr(
        http_body(&second, &body_len),
        "\"rb1_bytes_max_since_status\":500,"
    ));
}

void test_can_page_shows_the_settings_just_posted(void)
{
    static TcpPeerType post;
    static TcpPeerType page;
    static const char body[] = "baud1=500000&mode1=2&mode2=3";
    const char *text;

    bring_up_for_tcp();
    http_post(
        &post,
        50426U,
        "/can.cgi",
        (const uint8_t *)body,
        sizeof(body) - 1U
    );
    http_get(&page, 50427U, "/can.shtml");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&page));
    text = response_text(&page);
    /* The page's dropdowns hold the same texts: look right after the tags. */
    TEST_ASSERT_NOT_NULL(strstr(text, "<!--#baud1-->500 kbit/s"));
    TEST_ASSERT_NOT_NULL(strstr(text, "<!--#mode1-->listen only"));
    TEST_ASSERT_NOT_NULL(strstr(text, "<!--#baud2-->250 kbit/s"));
    TEST_ASSERT_NOT_NULL(strstr(text, "<!--#mode2-->off"));
}

/* ===== 17: SD card ===== */

/* /api/card renders the CID and CSD from the snapshot. The CID's text fields
 * are raw register bytes: a non-printable one is shown as '?'. */
void test_api_card_renders_the_card_from_the_snapshot(void)
{
    static TcpPeerType conn;
    size_t body_len;

    test_app_hooks.card_present = 1U;
    test_app_hooks.card_cid     = (SdCidRegisterType){
            .manufacturerId     = 3U,
            .oemId              = {'S', 'D'},
            .productName        = {'S', 'U', '3', '2', '\x01'},
            .revisionMajor      = 8U,
            .revisionMinor      = 0U,
            .serialNumber       = 305419896UL,
            .manufacturingYear  = 2023U,
            .manufacturingMonth = 7U,
    };
    test_app_hooks.card_sector_count = 62333952U; /* 30436 MiB */

    bring_up_for_tcp();
    http_get(&conn, 50430U, "/api/card");

    TEST_ASSERT_EQUAL_UINT(200U, http_status(&conn));
    TEST_ASSERT_EQUAL_STRING(
        "{\"present\":true,\"manufacturer_id\":3,\"oem_id\":\"SD\","
        "\"product_name\":\"SU32?\",\"revision\":\"8.0\","
        "\"serial\":305419896,\"manufactured\":\"2023-07\","
        "\"capacity_mb\":30436}",
        http_body(&conn, &body_len)
    );
}

/* The card is state: a card that appears (e.g. after a re-initialisation)
 * shows on the next response, without waiting for the periodic publish. Its
 * CID is printable, so every byte shows whether it was copied. */
void test_api_card_shows_a_card_change_at_once(void)
{
    static TcpPeerType before;
    static TcpPeerType after;
    uint32_t start;
    size_t body_len;

    bring_up_for_tcp();
    http_get(&before, 50431U, "/api/card");
    TEST_ASSERT_NOT_NULL(
        strstr(http_body(&before, &body_len), "{\"present\":false,")
    );

    wait_for_publish();
    start                       = test_eth_tick();
    test_app_hooks.card_present = 1U;
    test_app_hooks.card_cid     = (SdCidRegisterType){
            .manufacturerId     = 27U,
            .oemId              = {'S', 'M'},
            .productName        = {'E', 'B', '1', 'Q', 'T'},
            .revisionMajor      = 3U,
            .revisionMinor      = 1U,
            .serialNumber       = 42UL,
            .manufacturingYear  = 2021U,
            .manufacturingMonth = 11U,
    };
    test_app_hooks.card_sector_count = 2048U; /* 1 MiB */
    http_get(&after, 50432U, "/api/card");

    TEST_ASSERT_TRUE((test_eth_tick() - start) < NET_MSG_SNAPSHOT_PERIOD_MS);
    TEST_ASSERT_EQUAL_STRING(
        "{\"present\":true,\"manufacturer_id\":27,\"oem_id\":\"SM\","
        "\"product_name\":\"EB1QT\",\"revision\":\"3.1\","
        "\"serial\":42,\"manufactured\":\"2021-11\",\"capacity_mb\":1}",
        http_body(&after, &body_len)
    );
}
