#include <string.h>

#include "unity.h"

#include "EthAbs.h"
#include "EthAppPort.h"

#include "eth_frames.h"
#include "tcp_peer.h"
#include "test_eth_wire.h"

#define DEVICE_PORT    80U
#define MAX_CONNS      16U
#define ISS_BASE       0x10000000UL
#define ISS_PER_PORT   0x00100000UL
#define ISS_PER_REOPEN 0x00010000UL

static struct
{
    uint8_t peer_mac[6];
    uint32_t peer_ip;
    uint8_t device_mac[6];
    uint32_t device_ip;
    TcpPeerType *conns[MAX_CONNS];
    uint32_t conn_count;
    uint32_t opens;
} Peer;

static bool AppPaused;
static bool NetPaused;

/* Sequence number comparison modulo 2^32. */
static bool seq_after(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

/* With many connections the peer can answer faster than one poll reads the
 * RX ring. Let the stack drain it (no time passes); its answers queue in the
 * capture FIFO for the next serve_tx(). */
static void inject(const uint8_t *frame, size_t len)
{
    bool queued = test_eth_inject_frame(frame, len);

    for (uint32_t i = 0U; !queued && (i < 8U); i++)
    {
        EthAbs_Poll();
        queued = test_eth_inject_frame(frame, len);
    }
    TEST_ASSERT_TRUE_MESSAGE(queued, "TCP peer: RX ring full");
}

static void
send_segment(TcpPeerType *conn, uint8_t flags, const uint8_t *data, size_t len)
{
    static uint8_t frame[TEST_ETH_MAX_FRAME_LEN];
    EthTcpHeaderType hdr = {
        .src_port = conn->port,
        .dst_port = DEVICE_PORT,
        .seq      = conn->snd_nxt,
        .ack      = ((flags & ETH_TCP_ACK) != 0U) ? conn->rcv_nxt : 0U,
        .flags    = flags,
        .window   = TCP_PEER_WINDOW,
        .mss      = ((flags & ETH_TCP_SYN) != 0U) ? TCP_PEER_MSS : 0U,
    };

    inject(
        frame,
        eth_build_tcp(
            frame,
            Peer.peer_mac,
            Peer.device_mac,
            Peer.peer_ip,
            Peer.device_ip,
            &hdr,
            data,
            len
        )
    );
}

static TcpPeerType *find_conn(uint16_t port)
{
    for (uint32_t i = 0U; i < Peer.conn_count; i++)
    {
        if (Peer.conns[i]->port == port)
        {
            return Peer.conns[i];
        }
    }
    return NULL;
}

static void register_conn(TcpPeerType *conn)
{
    for (uint32_t i = 0U; i < Peer.conn_count; i++)
    {
        if (Peer.conns[i] == conn)
        {
            return;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(Peer.conn_count < MAX_CONNS, "TCP peer: full");
    Peer.conns[Peer.conn_count] = conn;
    Peer.conn_count++;
}

static void handle_arp(const EthFrameType *frame)
{
    static uint8_t reply[64];

    if ((frame->arp.op == ETH_ARP_OP_REQUEST)
        && (frame->arp.target_ip == Peer.peer_ip))
    {
        inject(
            reply,
            eth_build_arp_reply(
                reply,
                Peer.peer_mac,
                Peer.peer_ip,
                frame->arp.sender_mac,
                frame->arp.sender_ip
            )
        );
    }
}

static void handle_segment(TcpPeerType *conn, const EthFrameType *frame)
{
    uint8_t flags = frame->tcp.flags;
    bool need_ack = false;
    uint32_t seq  = frame->tcp.seq;
    size_t len    = frame->tcp.data_len;

    if ((flags & ETH_TCP_RST) != 0U)
    {
        conn->state = TCP_PEER_RESET;
        return;
    }

    if (conn->state == TCP_PEER_SYN_SENT)
    {
        if (((flags & (ETH_TCP_SYN | ETH_TCP_ACK))
             == (ETH_TCP_SYN | ETH_TCP_ACK))
            && (frame->tcp.ack == (conn->iss + 1U)))
        {
            conn->rcv_nxt = seq + 1U;
            conn->snd_una = frame->tcp.ack;
            conn->snd_wnd = frame->tcp.window;
            conn->state   = TCP_PEER_ESTABLISHED;
            send_segment(conn, ETH_TCP_ACK, NULL, 0U);
        }
        return;
    }

    if (conn->state != TCP_PEER_ESTABLISHED)
    {
        return;
    }

    if (((flags & ETH_TCP_ACK) != 0U)
        && !seq_after(conn->snd_una, frame->tcp.ack)
        && !seq_after(frame->tcp.ack, conn->snd_nxt))
    {
        conn->snd_una = frame->tcp.ack;
        conn->snd_wnd = frame->tcp.window;
    }

    if (len > 0U)
    {
        if (seq == conn->rcv_nxt)
        {
            TEST_ASSERT_TRUE_MESSAGE(
                (conn->rx_len + len) <= sizeof(conn->rx),
                "TCP peer: RX buffer full"
            );
            memcpy(&conn->rx[conn->rx_len], frame->tcp.data, len);
            conn->rx_len += len;
            conn->rcv_nxt += (uint32_t)len;
        }
        need_ack = true; /* in order: ACK it; otherwise duplicate ACK */
    }

    if (((flags & ETH_TCP_FIN) != 0U) && ((seq + len) == conn->rcv_nxt))
    {
        conn->rcv_nxt++;
        conn->fin_received = true;
        need_ack           = true;
    }

    if (need_ack)
    {
        send_segment(conn, ETH_TCP_ACK, NULL, 0U);
    }
}

/* Hands every frame the device sent to its connection; drops the rest. */
static void serve_tx(void)
{
    static uint8_t buf[TEST_ETH_MAX_FRAME_LEN];
    EthFrameType frame;
    size_t len;

    while ((len = test_eth_pop_tx_frame(buf, sizeof(buf))) != 0U)
    {
        TcpPeerType *conn;

        TEST_ASSERT_TRUE(eth_frame_parse(buf, len, &frame));
        if (frame.type == ETH_TYPE_ARP)
        {
            handle_arp(&frame);
            continue;
        }
        if ((frame.ip.proto != ETH_IP_PROTO_TCP)
            || (frame.ip.dst != Peer.peer_ip)
            || (frame.tcp.src_port != DEVICE_PORT))
        {
            continue;
        }
        conn = find_conn(frame.tcp.dst_port);
        if (conn != NULL)
        {
            handle_segment(conn, &frame);
        }
    }
}

void tcp_peer_setup(
    const uint8_t peer_mac[6],
    uint32_t peer_ip,
    const uint8_t device_mac[6],
    uint32_t device_ip
)
{
    memset(&Peer, 0, sizeof(Peer));
    memcpy(Peer.peer_mac, peer_mac, sizeof(Peer.peer_mac));
    Peer.peer_ip = peer_ip;
    memcpy(Peer.device_mac, device_mac, sizeof(Peer.device_mac));
    Peer.device_ip = device_ip;
}

void tcp_peer_run(uint32_t ms)
{
    serve_tx();
    for (uint32_t t = 0U; t < ms; t += TCP_PEER_STEP_MS)
    {
        test_eth_tick_advance(TCP_PEER_STEP_MS);
        EthAbs_Poll();
        if (!NetPaused)
        {
            EthAppPortNet_Process();
        }
        if (!AppPaused)
        {
            EthAppPortApp_Process();
        }
        serve_tx();
    }
}

void tcp_peer_pause_app(bool paused)
{
    AppPaused = paused;
}

void tcp_peer_pause_net(bool paused)
{
    NetPaused = paused;
}

void tcp_peer_syn(TcpPeerType *conn, uint16_t port)
{
    memset(conn, 0, sizeof(*conn));
    conn->port = port;
    /* Distinct per port and per open, so a reopened port is a new
     * connection to the device. */
    conn->iss = ISS_BASE + ((uint32_t)port * ISS_PER_PORT)
                + (Peer.opens * ISS_PER_REOPEN);
    Peer.opens++;
    conn->snd_una = conn->iss;
    conn->snd_nxt = conn->iss;
    conn->state   = TCP_PEER_SYN_SENT;
    register_conn(conn);

    send_segment(conn, ETH_TCP_SYN, NULL, 0U);
    conn->snd_nxt++;
}

bool tcp_peer_connect(TcpPeerType *conn, uint16_t port)
{
    tcp_peer_syn(conn, port);
    for (uint32_t t = 0U;
         (t < TCP_PEER_TIMEOUT_MS) && (conn->state == TCP_PEER_SYN_SENT);
         t += TCP_PEER_STEP_MS)
    {
        tcp_peer_run(TCP_PEER_STEP_MS);
    }
    return conn->state == TCP_PEER_ESTABLISHED;
}

bool tcp_peer_send(TcpPeerType *conn, const void *data, size_t len)
{
    const uint8_t *bytes = data;
    size_t sent          = 0U;
    uint32_t waited      = 0U;

    while (sent < len)
    {
        uint32_t in_flight = conn->snd_nxt - conn->snd_una;
        uint32_t usable    = 0U;
        size_t chunk;

        if (conn->state != TCP_PEER_ESTABLISHED)
        {
            return false;
        }
        if (conn->snd_wnd > in_flight)
        {
            usable = conn->snd_wnd - in_flight;
        }
        if (usable == 0U)
        {
            if (waited >= TCP_PEER_TIMEOUT_MS)
            {
                return false;
            }
            conn->window_waits++;
            tcp_peer_run(TCP_PEER_STEP_MS);
            waited += TCP_PEER_STEP_MS;
            continue;
        }

        chunk = len - sent;
        if (chunk > TCP_PEER_MSS)
        {
            chunk = TCP_PEER_MSS;
        }
        if (chunk > usable)
        {
            chunk = usable;
        }

        send_segment(conn, ETH_TCP_PSH | ETH_TCP_ACK, &bytes[sent], chunk);
        conn->snd_nxt += (uint32_t)chunk;
        sent += chunk;
    }

    return true;
}

bool tcp_peer_wait_fin(TcpPeerType *conn)
{
    for (uint32_t t = 0U; (t < TCP_PEER_TIMEOUT_MS) && !conn->fin_received
                          && (conn->state == TCP_PEER_ESTABLISHED);
         t += TCP_PEER_STEP_MS)
    {
        tcp_peer_run(TCP_PEER_STEP_MS);
    }
    return conn->fin_received;
}

bool tcp_peer_close(TcpPeerType *conn)
{
    if (conn->state != TCP_PEER_ESTABLISHED)
    {
        return false;
    }

    send_segment(conn, ETH_TCP_FIN | ETH_TCP_ACK, NULL, 0U);
    conn->snd_nxt++;

    for (uint32_t t = 0U;
         (t < TCP_PEER_TIMEOUT_MS) && (conn->snd_una != conn->snd_nxt)
         && (conn->state == TCP_PEER_ESTABLISHED);
         t += TCP_PEER_STEP_MS)
    {
        tcp_peer_run(TCP_PEER_STEP_MS);
    }
    return conn->snd_una == conn->snd_nxt;
}
