#include <string.h>

#include "eth_frames.h"

#define ETH_HDR_LEN  14U
#define ARP_LEN      28U
#define IPV4_HDR_LEN 20U
#define ICMP_HDR_LEN 8U
#define UDP_HDR_LEN  8U
#define TCP_HDR_LEN  20U
#define TCP_OPT_MSS  2U

#define DHCP_FIXED_LEN    236U /* BOOTP header up to the magic cookie */
#define DHCP_MAGIC_COOKIE 0x63825363UL
#define DHCP_OPT_PAD      0U
#define DHCP_OPT_MASK     1U
#define DHCP_OPT_ROUTER   3U
#define DHCP_OPT_REQ_IP   50U
#define DHCP_OPT_LEASE    51U
#define DHCP_OPT_MSG_TYPE 53U
#define DHCP_OPT_SERVER   54U
#define DHCP_OPT_END      255U

static const uint8_t EthBroadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint8_t EthZeroMac[6]   = {0};

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
           | ((uint32_t)p[2] << 8) | p[3];
}

/* RFC 1071 Internet checksum. */
static uint16_t inet_checksum(const uint8_t *data, size_t len)
{
    uint32_t sum = 0U;

    for (size_t i = 0U; (i + 1U) < len; i += 2U)
    {
        sum += get16(&data[i]);
    }
    if ((len & 1U) != 0U)
    {
        sum += (uint32_t)data[len - 1U] << 8;
    }
    while ((sum >> 16) != 0U)
    {
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }

    return (uint16_t)~sum;
}

static size_t put_eth_header(
    uint8_t *buf,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint16_t type
)
{
    memcpy(&buf[0], dst, 6);
    memcpy(&buf[6], src, 6);
    put16(&buf[12], type);
    return ETH_HDR_LEN;
}

static size_t put_arp(
    uint8_t *buf,
    uint16_t op,
    const uint8_t sender_mac[6],
    uint32_t sender_ip,
    const uint8_t target_mac[6],
    uint32_t target_ip
)
{
    put16(&buf[0], 1U); /* Ethernet */
    put16(&buf[2], ETH_TYPE_IPV4);
    buf[4] = 6U;
    buf[5] = 4U;
    put16(&buf[6], op);
    memcpy(&buf[8], sender_mac, 6);
    put32(&buf[14], sender_ip);
    memcpy(&buf[18], target_mac, 6);
    put32(&buf[24], target_ip);
    return ARP_LEN;
}

size_t eth_build_arp_request(
    uint8_t *buf,
    const uint8_t sender_mac[6],
    uint32_t sender_ip,
    uint32_t target_ip
)
{
    size_t len = put_eth_header(buf, EthBroadcast, sender_mac, ETH_TYPE_ARP);

    len += put_arp(
        &buf[len],
        ETH_ARP_OP_REQUEST,
        sender_mac,
        sender_ip,
        EthZeroMac,
        target_ip
    );
    return len;
}

size_t eth_build_arp_reply(
    uint8_t *buf,
    const uint8_t sender_mac[6],
    uint32_t sender_ip,
    const uint8_t target_mac[6],
    uint32_t target_ip
)
{
    size_t len = put_eth_header(buf, target_mac, sender_mac, ETH_TYPE_ARP);

    len += put_arp(
        &buf[len],
        ETH_ARP_OP_REPLY,
        sender_mac,
        sender_ip,
        target_mac,
        target_ip
    );
    return len;
}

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
)
{
    size_t len      = put_eth_header(buf, dst_mac, src_mac, ETH_TYPE_IPV4);
    uint8_t *ip     = &buf[len];
    uint8_t *icmp   = &ip[IPV4_HDR_LEN];
    size_t icmp_len = ICMP_HDR_LEN + data_len;

    memset(ip, 0, IPV4_HDR_LEN);
    ip[0] = 0x45U; /* IPv4, 20-byte header */
    put16(&ip[2], (uint16_t)(IPV4_HDR_LEN + icmp_len));
    ip[8] = 64U; /* TTL */
    ip[9] = ETH_IP_PROTO_ICMP;
    put32(&ip[12], src_ip);
    put32(&ip[16], dst_ip);
    put16(&ip[10], inet_checksum(ip, IPV4_HDR_LEN));

    icmp[0] = ETH_ICMP_ECHO_REQUEST;
    icmp[1] = 0U;
    put16(&icmp[2], 0U);
    put16(&icmp[4], id);
    put16(&icmp[6], seq);
    memcpy(&icmp[ICMP_HDR_LEN], data, data_len);
    put16(&icmp[2], inet_checksum(icmp, icmp_len));

    return len + IPV4_HDR_LEN + icmp_len;
}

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
)
{
    size_t len     = put_eth_header(buf, dst_mac, src_mac, ETH_TYPE_IPV4);
    uint8_t *ip    = &buf[len];
    uint8_t *udp   = &ip[IPV4_HDR_LEN];
    size_t udp_len = UDP_HDR_LEN + data_len;

    memset(ip, 0, IPV4_HDR_LEN);
    ip[0] = 0x45U; /* IPv4, 20-byte header */
    put16(&ip[2], (uint16_t)(IPV4_HDR_LEN + udp_len));
    ip[8] = 64U; /* TTL */
    ip[9] = ETH_IP_PROTO_UDP;
    put32(&ip[12], src_ip);
    put32(&ip[16], dst_ip);
    put16(&ip[10], inet_checksum(ip, IPV4_HDR_LEN));

    put16(&udp[0], src_port);
    put16(&udp[2], dst_port);
    put16(&udp[4], (uint16_t)udp_len);
    put16(&udp[6], 0U);
    memcpy(&udp[UDP_HDR_LEN], data, data_len);

    return len + IPV4_HDR_LEN + udp_len;
}

/* TCP checksum over the IPv4 pseudo header and the segment. */
static uint16_t tcp_checksum(
    uint32_t src_ip,
    uint32_t dst_ip,
    const uint8_t *segment,
    size_t len
)
{
    uint8_t pseudo[12];
    uint32_t sum;

    put32(&pseudo[0], src_ip);
    put32(&pseudo[4], dst_ip);
    pseudo[8] = 0U;
    pseudo[9] = ETH_IP_PROTO_TCP;
    put16(&pseudo[10], (uint16_t)len);

    /* inet_checksum() returns the complement; undo it to add both parts. */
    sum = (uint32_t)(uint16_t)~inet_checksum(pseudo, sizeof(pseudo))
          + (uint32_t)(uint16_t)~inet_checksum(segment, len);
    while ((sum >> 16) != 0U)
    {
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }

    return (uint16_t)~sum;
}

size_t eth_build_tcp(
    uint8_t *buf,
    const uint8_t src_mac[6],
    const uint8_t dst_mac[6],
    uint32_t src_ip,
    uint32_t dst_ip,
    const EthTcpHeaderType *hdr,
    const uint8_t *data,
    size_t data_len
)
{
    size_t len     = put_eth_header(buf, dst_mac, src_mac, ETH_TYPE_IPV4);
    uint8_t *ip    = &buf[len];
    uint8_t *tcp   = &ip[IPV4_HDR_LEN];
    size_t hdr_len = TCP_HDR_LEN + ((hdr->mss != 0U) ? 4U : 0U);
    size_t tcp_len = hdr_len + data_len;

    memset(ip, 0, IPV4_HDR_LEN);
    ip[0] = 0x45U; /* IPv4, 20-byte header */
    put16(&ip[2], (uint16_t)(IPV4_HDR_LEN + tcp_len));
    ip[8] = 64U; /* TTL */
    ip[9] = ETH_IP_PROTO_TCP;
    put32(&ip[12], src_ip);
    put32(&ip[16], dst_ip);
    put16(&ip[10], inet_checksum(ip, IPV4_HDR_LEN));

    memset(tcp, 0, hdr_len);
    put16(&tcp[0], hdr->src_port);
    put16(&tcp[2], hdr->dst_port);
    put32(&tcp[4], hdr->seq);
    put32(&tcp[8], hdr->ack);
    tcp[12] = (uint8_t)((hdr_len / 4U) << 4);
    tcp[13] = hdr->flags;
    put16(&tcp[14], hdr->window);
    if (hdr->mss != 0U)
    {
        tcp[20] = TCP_OPT_MSS;
        tcp[21] = 4U;
        put16(&tcp[22], hdr->mss);
    }
    if (data_len != 0U)
    {
        memcpy(&tcp[hdr_len], data, data_len);
    }
    put16(&tcp[16], tcp_checksum(src_ip, dst_ip, tcp, tcp_len));

    return len + IPV4_HDR_LEN + tcp_len;
}

/* Value of the MSS option, 0 if the options don't carry one. */
static uint16_t tcp_parse_mss(const uint8_t *opt, size_t len)
{
    size_t i = 0U;

    while (i < len)
    {
        if (opt[i] == 0U) /* end of options */
        {
            break;
        }
        if (opt[i] == 1U) /* NOP */
        {
            i++;
            continue;
        }
        if (((i + 2U) > len) || (opt[i + 1U] < 2U) || ((i + opt[i + 1U]) > len))
        {
            break;
        }
        if ((opt[i] == TCP_OPT_MSS) && (opt[i + 1U] == 4U))
        {
            return get16(&opt[i + 2U]);
        }
        i += opt[i + 1U];
    }

    return 0U;
}

static size_t put_dhcp_opt32(uint8_t *p, uint8_t code, uint32_t value)
{
    p[0] = code;
    p[1] = 4U;
    put32(&p[2], value);
    return 6U;
}

size_t eth_build_dhcp_reply(
    uint8_t *buf,
    const uint8_t server_mac[6],
    const EthDhcpReplyType *reply
)
{
    uint8_t msg[300];
    size_t len = DHCP_FIXED_LEN;

    memset(msg, 0, sizeof(msg));
    msg[0] = 2U; /* BOOTREPLY */
    msg[1] = 1U; /* Ethernet */
    msg[2] = 6U;
    put32(&msg[4], reply->xid);
    put32(&msg[16], reply->your_ip);
    put32(&msg[20], reply->server_ip);
    memcpy(&msg[28], reply->client_mac, 6);

    put32(&msg[len], DHCP_MAGIC_COOKIE);
    len += 4U;
    msg[len++] = DHCP_OPT_MSG_TYPE;
    msg[len++] = 1U;
    msg[len++] = reply->msg_type;
    len += put_dhcp_opt32(&msg[len], DHCP_OPT_SERVER, reply->server_ip);
    len += put_dhcp_opt32(&msg[len], DHCP_OPT_LEASE, reply->lease_s);
    len += put_dhcp_opt32(&msg[len], DHCP_OPT_MASK, reply->netmask);
    len += put_dhcp_opt32(&msg[len], DHCP_OPT_ROUTER, reply->router);
    msg[len++] = DHCP_OPT_END;

    return eth_build_udp(
        buf,
        server_mac,
        EthBroadcast,
        reply->server_ip,
        ETH_IP4(255, 255, 255, 255),
        ETH_DHCP_SERVER_PORT,
        ETH_DHCP_CLIENT_PORT,
        msg,
        len
    );
}

bool eth_dhcp_parse(const uint8_t *data, size_t len, EthDhcpType *out)
{
    size_t i = DHCP_FIXED_LEN + 4U;

    memset(out, 0, sizeof(*out));

    if ((len < i) || (get32(&data[DHCP_FIXED_LEN]) != DHCP_MAGIC_COOKIE))
    {
        return false;
    }

    out->op     = data[0];
    out->xid    = get32(&data[4]);
    out->ciaddr = get32(&data[12]);
    out->yiaddr = get32(&data[16]);
    memcpy(out->chaddr, &data[28], 6);

    while ((i < len) && (data[i] != DHCP_OPT_END))
    {
        uint8_t code = data[i];
        uint8_t olen;

        if (code == DHCP_OPT_PAD)
        {
            i++;
            continue;
        }
        if ((i + 2U) > len)
        {
            break;
        }
        olen = data[i + 1U];
        if ((i + 2U + olen) > len)
        {
            break;
        }

        if ((code == DHCP_OPT_MSG_TYPE) && (olen >= 1U))
        {
            out->msg_type = data[i + 2U];
        }
        else if ((code == DHCP_OPT_REQ_IP) && (olen >= 4U))
        {
            out->requested_ip = get32(&data[i + 2U]);
        }
        else if ((code == DHCP_OPT_SERVER) && (olen >= 4U))
        {
            out->server_id = get32(&data[i + 2U]);
        }
        i += 2U + olen;
    }

    return true;
}

size_t eth_build_raw(
    uint8_t *buf,
    const uint8_t dst_mac[6],
    const uint8_t src_mac[6],
    uint16_t type,
    const uint8_t *payload,
    size_t payload_len
)
{
    size_t len = put_eth_header(buf, dst_mac, src_mac, type);

    memcpy(&buf[len], payload, payload_len);
    return len + payload_len;
}

bool eth_frame_parse(const uint8_t *frame, size_t len, EthFrameType *out)
{
    const uint8_t *p;
    size_t remaining;

    memset(out, 0, sizeof(*out));

    if (len < ETH_HDR_LEN)
    {
        return false;
    }

    memcpy(out->dst, &frame[0], 6);
    memcpy(out->src, &frame[6], 6);
    out->type = get16(&frame[12]);
    p         = &frame[ETH_HDR_LEN];
    remaining = len - ETH_HDR_LEN;

    if ((out->type == ETH_TYPE_ARP) && (remaining >= ARP_LEN))
    {
        out->arp.op = get16(&p[6]);
        memcpy(out->arp.sender_mac, &p[8], 6);
        out->arp.sender_ip = get32(&p[14]);
        memcpy(out->arp.target_mac, &p[18], 6);
        out->arp.target_ip = get32(&p[24]);
    }
    else if ((out->type == ETH_TYPE_IPV4) && (remaining >= IPV4_HDR_LEN))
    {
        size_t ihl       = (size_t)(p[0] & 0x0FU) * 4U;
        size_t total_len = get16(&p[2]);

        if ((ihl < IPV4_HDR_LEN) || (total_len < ihl)
            || (total_len > remaining))
        {
            return true;
        }

        out->ip.proto       = p[9];
        out->ip.src         = get32(&p[12]);
        out->ip.dst         = get32(&p[16]);
        out->ip.payload     = &p[ihl];
        out->ip.payload_len = total_len - ihl;

        if ((out->ip.proto == ETH_IP_PROTO_ICMP)
            && (out->ip.payload_len >= ICMP_HDR_LEN))
        {
            out->icmp.type     = out->ip.payload[0];
            out->icmp.id       = get16(&out->ip.payload[4]);
            out->icmp.seq      = get16(&out->ip.payload[6]);
            out->icmp.data     = &out->ip.payload[ICMP_HDR_LEN];
            out->icmp.data_len = out->ip.payload_len - ICMP_HDR_LEN;
        }
        else if ((out->ip.proto == ETH_IP_PROTO_UDP)
                 && (out->ip.payload_len >= UDP_HDR_LEN))
        {
            out->udp.src_port = get16(&out->ip.payload[0]);
            out->udp.dst_port = get16(&out->ip.payload[2]);
            out->udp.data     = &out->ip.payload[UDP_HDR_LEN];
            out->udp.data_len = out->ip.payload_len - UDP_HDR_LEN;
        }
        else if ((out->ip.proto == ETH_IP_PROTO_TCP)
                 && (out->ip.payload_len >= TCP_HDR_LEN))
        {
            const uint8_t *tcp = out->ip.payload;
            size_t doff        = (size_t)(tcp[12] >> 4) * 4U;

            if ((doff < TCP_HDR_LEN) || (doff > out->ip.payload_len))
            {
                return true;
            }

            out->tcp.src_port = get16(&tcp[0]);
            out->tcp.dst_port = get16(&tcp[2]);
            out->tcp.seq      = get32(&tcp[4]);
            out->tcp.ack      = get32(&tcp[8]);
            out->tcp.flags    = tcp[13];
            out->tcp.window   = get16(&tcp[14]);
            out->tcp.mss = tcp_parse_mss(&tcp[TCP_HDR_LEN], doff - TCP_HDR_LEN);
            out->tcp.data     = &tcp[doff];
            out->tcp.data_len = out->ip.payload_len - doff;
        }
    }

    return true;
}
