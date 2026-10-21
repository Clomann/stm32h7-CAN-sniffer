/*
 * Minimal frame builder/parser for the Ethernet harness: Ethernet II, ARP,
 * IPv4, ICMP echo, UDP, DHCP, TCP. Multi-byte fields in the structs are host
 * order; IPv4 addresses are host-order uint32_t (see ETH_IP4()).
 */
#ifndef ETH_FRAMES_H
#define ETH_FRAMES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ETH_IP4(a, b, c, d)                                                    \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8)      \
     | (uint32_t)(d))

#define ETH_TYPE_IPV4 0x0800U
#define ETH_TYPE_ARP  0x0806U

#define ETH_ARP_OP_REQUEST 1U
#define ETH_ARP_OP_REPLY   2U

#define ETH_IP_PROTO_ICMP 1U
#define ETH_IP_PROTO_IGMP 2U
#define ETH_IP_PROTO_TCP  6U
#define ETH_IP_PROTO_UDP  17U

#define ETH_ICMP_ECHO_REPLY   0U
#define ETH_ICMP_ECHO_REQUEST 8U

#define ETH_DHCP_SERVER_PORT 67U
#define ETH_DHCP_CLIENT_PORT 68U

/* TCP header flags */
#define ETH_TCP_FIN 0x01U
#define ETH_TCP_SYN 0x02U
#define ETH_TCP_RST 0x04U
#define ETH_TCP_PSH 0x08U
#define ETH_TCP_ACK 0x10U

/* DHCP message types (option 53) */
#define ETH_DHCP_DISCOVER 1U
#define ETH_DHCP_OFFER    2U
#define ETH_DHCP_REQUEST  3U
#define ETH_DHCP_ACK      5U

typedef struct
{
    uint8_t dst[6];
    uint8_t src[6];
    uint16_t type;

    struct
    {
        uint16_t op;
        uint8_t sender_mac[6];
        uint32_t sender_ip;
        uint8_t target_mac[6];
        uint32_t target_ip;
    } arp;

    struct
    {
        uint8_t proto;
        uint32_t src;
        uint32_t dst;
        const uint8_t *payload;
        size_t payload_len;
    } ip;

    struct
    {
        uint8_t type;
        uint16_t id;
        uint16_t seq;
        const uint8_t *data;
        size_t data_len;
    } icmp;

    struct
    {
        uint16_t src_port;
        uint16_t dst_port;
        const uint8_t *data;
        size_t data_len;
    } udp;

    struct
    {
        uint16_t src_port;
        uint16_t dst_port;
        uint32_t seq;
        uint32_t ack;
        uint8_t flags;
        uint16_t window;
        uint16_t mss; /* MSS option, 0 if absent */
        const uint8_t *data;
        size_t data_len;
    } tcp;
} EthFrameType;

typedef struct
{
    uint16_t src_port;
    uint16_t dst_port;
    uint32_t seq;
    uint32_t ack;
    uint8_t flags;
    uint16_t window;
    uint16_t mss; /* sent as MSS option if non-zero */
} EthTcpHeaderType;

typedef struct
{
    uint8_t op;
    uint32_t xid;
    uint32_t ciaddr;
    uint32_t yiaddr;
    uint8_t chaddr[6];
    uint8_t msg_type; /* option 53, 0 if absent */
    uint32_t requested_ip; /* option 50, 0 if absent */
    uint32_t server_id; /* option 54, 0 if absent */
} EthDhcpType;

typedef struct
{
    uint8_t msg_type; /* ETH_DHCP_OFFER or ETH_DHCP_ACK */
    uint32_t xid;
    uint8_t client_mac[6];
    uint32_t your_ip;
    uint32_t server_ip;
    uint32_t netmask;
    uint32_t router;
    uint32_t lease_s;
} EthDhcpReplyType;

/* Parses what it recognises; fields of other layers stay zero.
 * Returns false if the frame is shorter than an Ethernet header. */
bool eth_frame_parse(const uint8_t *frame, size_t len, EthFrameType *out);

/* Broadcast ARP request "who has target_ip, tell sender_ip". */
size_t eth_build_arp_request(
    uint8_t *buf,
    const uint8_t sender_mac[6],
    uint32_t sender_ip,
    uint32_t target_ip
);

/* Unicast ARP reply "sender_ip is at sender_mac". */
size_t eth_build_arp_reply(
    uint8_t *buf,
    const uint8_t sender_mac[6],
    uint32_t sender_ip,
    const uint8_t target_mac[6],
    uint32_t target_ip
);

/* ICMP echo request with valid IPv4 and ICMP checksums. */
size_t eth_build_icmp_echo_request(
    uint8_t *buf,
    const uint8_t src_mac[6],
    const uint8_t dst_mac[6],
    uint32_t src_ip,
    uint32_t dst_ip,
    uint16_t id,
    uint16_t seq,
    const uint8_t *data,
    size_t data_len
);

/* IPv4/UDP datagram with a valid IPv4 header checksum; UDP checksum 0
 * ("none", allowed for IPv4). */
size_t eth_build_udp(
    uint8_t *buf,
    const uint8_t src_mac[6],
    const uint8_t dst_mac[6],
    uint32_t src_ip,
    uint32_t dst_ip,
    uint16_t src_port,
    uint16_t dst_port,
    const uint8_t *data,
    size_t data_len
);

/* IPv4/TCP segment with valid IPv4 and TCP checksums. */
size_t eth_build_tcp(
    uint8_t *buf,
    const uint8_t src_mac[6],
    const uint8_t dst_mac[6],
    uint32_t src_ip,
    uint32_t dst_ip,
    const EthTcpHeaderType *hdr,
    const uint8_t *data,
    size_t data_len
);

/* DHCP OFFER/ACK from a server, sent to the broadcast addresses. */
size_t eth_build_dhcp_reply(
    uint8_t *buf,
    const uint8_t server_mac[6],
    const EthDhcpReplyType *reply
);

/* Parses a DHCP message (the UDP payload).
 * Returns false if it is too short or lacks the magic cookie. */
bool eth_dhcp_parse(const uint8_t *data, size_t len, EthDhcpType *out);

/* Ethernet frame with an arbitrary EtherType and payload. */
size_t eth_build_raw(
    uint8_t *buf,
    const uint8_t dst_mac[6],
    const uint8_t src_mac[6],
    uint16_t type,
    const uint8_t *payload,
    size_t payload_len
);

#endif /* ETH_FRAMES_H */
