/*
 * Minimal frame builder/parser for the Ethernet harness: Ethernet II, ARP,
 * IPv4, ICMP echo, UDP. Multi-byte fields in the structs are host order;
 * IPv4 addresses are host-order uint32_t (see ETH_IP4()).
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
#define ETH_IP_PROTO_UDP  17U

#define ETH_ICMP_ECHO_REPLY   0U
#define ETH_ICMP_ECHO_REQUEST 8U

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
} EthFrameType;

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
