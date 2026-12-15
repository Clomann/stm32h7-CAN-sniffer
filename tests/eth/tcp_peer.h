/*
 * Minimal TCP client on the wire side of the Ethernet harness:
 * SYN -> ACK -> request -> ACK data -> FIN.
 *
 * Assumes a lossless wire: no retransmission, no reordering, no window
 * scaling. Every segment from the device is ACKed at once; data is sent only
 * within the window the device advertises.
 *
 * Time only moves inside tcp_peer_run(), which advances the fake tick, calls
 * EthAbs_Poll(), EthAppPortNet_Process() and EthAppPortApp_Process() (as
 * Core0Task0's loop does) and hands every frame the device sends to the
 * matching connection. ARP requests for the peer's address are answered there
 * too.
 */
#ifndef TCP_PEER_H
#define TCP_PEER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TCP_PEER_MSS        1460U
#define TCP_PEER_WINDOW     65535U
#define TCP_PEER_RX_CAP     (64U * 1024U)
#define TCP_PEER_STEP_MS    10U
#define TCP_PEER_TIMEOUT_MS 10000U

typedef uint8_t TcpPeerStateType;

#define TCP_PEER_CLOSED      ((TcpPeerStateType)0U)
#define TCP_PEER_SYN_SENT    ((TcpPeerStateType)1U)
#define TCP_PEER_ESTABLISHED ((TcpPeerStateType)2U)
#define TCP_PEER_RESET       ((TcpPeerStateType)3U)

typedef struct
{
    uint16_t port; /* peer side; the device side is always port 80 */
    TcpPeerStateType state;

    uint32_t iss;
    uint32_t snd_una; /* oldest byte the device has not ACKed */
    uint32_t snd_nxt;
    uint32_t snd_wnd; /* window the device advertised last */
    uint32_t rcv_nxt;

    bool fin_received; /* the device closed its side */
    uint32_t window_waits; /* polls tcp_peer_send() spent on a full window */

    size_t rx_len;
    uint8_t rx[TCP_PEER_RX_CAP]; /* byte stream received from the device */
} TcpPeerType;

/* Addresses of both ends. Forgets all connections. */
void tcp_peer_setup(
    const uint8_t peer_mac[6],
    uint32_t peer_ip,
    const uint8_t device_mac[6],
    uint32_t device_ip
);

/* Sends a SYN from the given port (resets the connection first) without
 * polling. Lets tests open several connections at the same instant. */
void tcp_peer_syn(TcpPeerType *conn, uint16_t port);

/* tcp_peer_syn() and run until the handshake completes. */
bool tcp_peer_connect(TcpPeerType *conn, uint16_t port);

/* Advances the fake tick by ms in TCP_PEER_STEP_MS steps, polling the stack
 * and serving the device's frames after each step. */
void tcp_peer_run(uint32_t ms);

/* Sends data, never more than the device's window allows; waits for the
 * window to open as needed. Returns false on timeout or reset. */
bool tcp_peer_send(TcpPeerType *conn, const void *data, size_t len);

/* Runs until the device has closed its side (FIN). Returns false on timeout
 * or reset. */
bool tcp_peer_wait_fin(TcpPeerType *conn);

/* Sends FIN and runs until the device ACKs it. */
bool tcp_peer_close(TcpPeerType *conn);

/* While paused, tcp_peer_run() skips EthAppPortApp_Process(): requests the web
 * side sent to the application stay unanswered. */
void tcp_peer_pause_app(bool paused);

/* While paused, tcp_peer_run() skips EthAppPortNet_Process(): replies of the
 * application stay in the Channel, and requests waiting for room or a credit
 * are not sent from there. */
void tcp_peer_pause_net(bool paused);

#endif /* TCP_PEER_H */
