#include "mod_eth.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define NAT_GW_IP   0x0A000202u /* 10.0.2.2 */
#define NAT_DNS_IP  0x0A000203u /* 10.0.2.3 (DNS + virtual echo/HTTP) */
#define HOST_LOOP   0x7F000001u /* 127.0.0.1 */

#define ETH_TYPE_IPV4 0x0800u
#define ETH_TYPE_ARP  0x0806u

#define IP_PROTO_ICMP 1u
#define IP_PROTO_TCP  6u
#define IP_PROTO_UDP  17u

#define TCP_FIN 0x01u
#define TCP_SYN 0x02u
#define TCP_RST 0x04u
#define TCP_PSH 0x08u
#define TCP_ACK 0x10u

#define TCP_ST_CLOSED      0
#define TCP_ST_CONNECTING  1
#define TCP_ST_ESTABLISHED 2
#define TCP_ST_FIN_WAIT    3
#define TCP_ST_INBOUND     4

static const uint8_t NAT_GW_MAC[6] = {0x52, 0x54, 0x00, 0x00, 0x00, 0x02};

static uint64_t nat_now_ms(void) {
    struct timespec t = {0, 0};
    (void)clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static uint16_t rd_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void wr_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void wr_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static uint16_t ip_checksum(const uint8_t *data, size_t len) {
    uint32_t sum = 0;
    size_t i = 0;
    while (i + 1 < len) {
        sum += (uint32_t)(((uint16_t)data[i] << 8) | (uint16_t)data[i + 1]);
        i += 2;
    }
    if (i < len) {
        sum += (uint32_t)((uint16_t)data[i] << 8);
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFu) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xFFFFu);
}

static uint16_t l4_checksum(uint32_t src_ip, uint32_t dst_ip, uint8_t proto,
                            const uint8_t *seg, size_t len) {
    uint32_t sum = 0;
    sum += (src_ip >> 16) & 0xFFFFu;
    sum += src_ip & 0xFFFFu;
    sum += (dst_ip >> 16) & 0xFFFFu;
    sum += dst_ip & 0xFFFFu;
    sum += (uint32_t)proto;
    sum += (uint32_t)len;
    size_t i = 0;
    while (i + 1 < len) {
        sum += (uint32_t)(((uint16_t)seg[i] << 8) | (uint16_t)seg[i + 1]);
        i += 2;
    }
    if (i < len) {
        sum += (uint32_t)((uint16_t)seg[i] << 8);
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFu) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xFFFFu);
}

static void set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
#ifdef SO_NOSIGPIPE
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
}

static ssize_t safe_send(int fd, const void *buf, size_t len) {
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    return send(fd, buf, len, flags);
}

static void rx_enqueue(mod_eth_t *e, const uint8_t *frame, size_t len) {
    if (len == 0 || len > ETH_MAX_FRAME) {
        e->drop_cnt++;
        return;
    }
    if (!(e->ctrl & ETH_CTRL_ENABLE)) {
        e->drop_cnt++;
        return;
    }
    if (e->rx_count >= ETH_RX_RING) {
        e->drop_cnt++;
        return;
    }
    memcpy(e->rx_buf[e->rx_head], frame, len);
    e->rx_len[e->rx_head] = (uint16_t)len;
    e->rx_head = (e->rx_head + 1u) % ETH_RX_RING;
    e->rx_count++;
    e->rx_cnt++;
}

static void nat_send_eth(mod_eth_t *e, uint16_t eth_type,
                         const uint8_t *payload, size_t plen) {
    if (14 + plen > ETH_MAX_FRAME) {
        e->drop_cnt++;
        return;
    }
    uint8_t frame[ETH_MAX_FRAME];
    const uint8_t *dst_mac = e->guest_mac_valid ? e->guest_mac : e->mac;
    memcpy(frame, dst_mac, 6);
    memcpy(frame + 6, NAT_GW_MAC, 6);
    wr_be16(frame + 12, eth_type);
    memcpy(frame + 14, payload, plen);
    rx_enqueue(e, frame, 14 + plen);
}

static void nat_send_ipv4(mod_eth_t *e, uint32_t src_ip, uint32_t dst_ip,
                          uint8_t proto, const uint8_t *l4, size_t l4_len) {
    if (20 + l4_len > ETH_MAX_FRAME - 14) {
        e->drop_cnt++;
        return;
    }
    uint8_t pkt[ETH_MAX_FRAME];
    pkt[0] = 0x45; /* IPv4, IHL=5 */
    pkt[1] = 0x00;
    wr_be16(pkt + 2, (uint16_t)(20 + l4_len));
    wr_be16(pkt + 4, (uint16_t)(++e->nat_ip_id & 0xFFFFu));
    wr_be16(pkt + 6, 0x0000);
    pkt[8] = 64;
    pkt[9] = proto;
    wr_be16(pkt + 10, 0);
    wr_be32(pkt + 12, src_ip);
    wr_be32(pkt + 16, dst_ip);
    uint16_t csum = ip_checksum(pkt, 20);
    wr_be16(pkt + 10, csum);
    memcpy(pkt + 20, l4, l4_len);
    nat_send_eth(e, ETH_TYPE_IPV4, pkt, 20 + l4_len);
}

static void nat_send_udp(mod_eth_t *e, uint32_t src_ip, uint16_t src_port,
                         uint32_t dst_ip, uint16_t dst_port,
                         const uint8_t *data, size_t len) {
    if (8 + len > 1472) {
        e->drop_cnt++;
        return;
    }
    uint8_t seg[1480];
    wr_be16(seg + 0, src_port);
    wr_be16(seg + 2, dst_port);
    wr_be16(seg + 4, (uint16_t)(8 + len));
    wr_be16(seg + 6, 0);
    if (len > 0) memcpy(seg + 8, data, len);
    uint16_t csum = l4_checksum(src_ip, dst_ip, IP_PROTO_UDP, seg, 8 + len);
    if (csum == 0) csum = 0xFFFFu;
    wr_be16(seg + 6, csum);
    nat_send_ipv4(e, src_ip, dst_ip, IP_PROTO_UDP, seg, 8 + len);
}

static void nat_send_tcp(mod_eth_t *e, uint32_t src_ip, uint16_t src_port,
                         uint32_t dst_ip, uint16_t dst_port,
                         uint32_t seq, uint32_t ack, uint8_t flags,
                         const uint8_t *data, size_t len) {
    if (20 + len > 1460) {
        e->drop_cnt++;
        return;
    }
    uint8_t seg[1480];
    wr_be16(seg + 0, src_port);
    wr_be16(seg + 2, dst_port);
    wr_be32(seg + 4, seq);
    wr_be32(seg + 8, ack);
    seg[12] = 0x50; /* data offset = 5 words (20 bytes) */
    seg[13] = flags;
    wr_be16(seg + 14, 16384); /* window */
    wr_be16(seg + 16, 0);
    wr_be16(seg + 18, 0);
    if (len > 0) memcpy(seg + 20, data, len);
    uint16_t csum = l4_checksum(src_ip, dst_ip, IP_PROTO_TCP, seg, 20 + len);
    wr_be16(seg + 16, csum);
    nat_send_ipv4(e, src_ip, dst_ip, IP_PROTO_TCP, seg, 20 + len);
}

static uint32_t translate_ip(uint32_t ip) {
    if (ip == NAT_GW_IP) return HOST_LOOP;
    return ip;
}

static void nat_handle_arp(mod_eth_t *e, const uint8_t *arp, size_t len) {
    if (len < 28) return;
    uint16_t htype = rd_be16(arp + 0);
    uint16_t ptype = rd_be16(arp + 2);
    uint8_t  hlen  = arp[4];
    uint8_t  plen  = arp[5];
    uint16_t oper  = rd_be16(arp + 6);
    if (htype != 1 || ptype != ETH_TYPE_IPV4 || hlen != 6 || plen != 4) return;
    if (oper != 1) return; /* request only */

    uint32_t spa = rd_be32(arp + 14);
    uint32_t tpa = rd_be32(arp + 24);
    memcpy(e->guest_mac, arp + 8, 6);
    e->guest_mac_valid = 1;

    if (tpa == NAT_GW_IP || tpa == NAT_DNS_IP) {
        uint8_t rep[28];
        wr_be16(rep + 0, 1);
        wr_be16(rep + 2, ETH_TYPE_IPV4);
        rep[4] = 6;
        rep[5] = 4;
        wr_be16(rep + 6, 2); /* reply */
        memcpy(rep + 8, NAT_GW_MAC, 6);
        wr_be32(rep + 14, tpa);
        memcpy(rep + 18, arp + 8, 6);
        wr_be32(rep + 24, spa);
        nat_send_eth(e, ETH_TYPE_ARP, rep, sizeof(rep));
    }
}

static void nat_handle_icmp(mod_eth_t *e, uint32_t src_ip, uint32_t dst_ip,
                            const uint8_t *icmp, size_t len) {
    if (len < 8) return;
    if (dst_ip != NAT_GW_IP && dst_ip != NAT_DNS_IP) return;
    if (icmp[0] == 8 && icmp[1] == 0) { /* Echo Request */
        uint8_t rep[1500];
        if (len > sizeof(rep)) return;
        memcpy(rep, icmp, len);
        rep[0] = 0; /* Echo Reply */
        rep[1] = 0;
        wr_be16(rep + 2, 0);
        uint16_t csum = ip_checksum(rep, len);
        wr_be16(rep + 2, csum);
        nat_send_ipv4(e, dst_ip, src_ip, IP_PROTO_ICMP, rep, len);
    }
}

static void nat_handle_dns(mod_eth_t *e, uint32_t src_ip, uint16_t src_port,
                           uint32_t dst_ip, uint16_t dst_port,
                           const uint8_t *q, size_t qlen) {
    if (qlen < 12) return;
    uint16_t txid    = rd_be16(q + 0);
    uint16_t qflags  = rd_be16(q + 2);
    uint16_t qdcount = rd_be16(q + 4);
    if (qdcount < 1) return;

    /* Parse QNAME */
    char name[256];
    size_t npos = 0;
    size_t pos = 12;
    while (pos < qlen) {
        uint8_t lab = q[pos++];
        if (lab == 0) break;
        if ((lab & 0xC0u) != 0) return; /* unsupported compression in query */
        if (pos + lab > qlen || npos + lab + 2 >= sizeof(name)) return;
        if (npos > 0) name[npos++] = '.';
        memcpy(name + npos, q + pos, lab);
        npos += lab;
        pos += lab;
    }
    name[npos] = '\0';
    if (pos + 4 > qlen) return;
    size_t qend = pos + 4;

    uint32_t ans_ip = 0;
    int found = 0;
    if (strcasecmp(name, "gateway") == 0 || strcasecmp(name, "gw") == 0 ||
        strcasecmp(name, "host") == 0 || strcasecmp(name, "localhost") == 0) {
        ans_ip = NAT_GW_IP;
        found = 1;
    } else if (strcasecmp(name, "dns") == 0 || strcasecmp(name, "echo") == 0 ||
               strcasecmp(name, "mayn.local") == 0) {
        ans_ip = NAT_DNS_IP;
        found = 1;
    } else {
        struct in_addr ia;
        if (inet_pton(AF_INET, name, &ia) == 1) {
            ans_ip = ntohl(ia.s_addr);
            found = 1;
        } else {
            struct addrinfo hints, *res = NULL;
            memset(&hints, 0, sizeof(hints));
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            if (getaddrinfo(name, NULL, &hints, &res) == 0 && res) {
                struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
                ans_ip = ntohl(sin->sin_addr.s_addr);
                found = 1;
                freeaddrinfo(res);
            }
        }
    }

    uint8_t resp[512];
    if (qend + 16 > sizeof(resp)) return;
    memcpy(resp, q, qend);
    wr_be16(resp + 0, txid);
    uint16_t rflags = (uint16_t)(0x8480u | (qflags & 0x0100u)); /* QR|AA|RA|(RD) */
    if (!found) rflags |= 0x0003u; /* NXDOMAIN */
    wr_be16(resp + 2, rflags);
    wr_be16(resp + 4, 1);
    wr_be16(resp + 6, found ? 1u : 0u);
    wr_be16(resp + 8, 0);
    wr_be16(resp + 10, 0);

    size_t rlen = qend;
    if (found) {
        wr_be16(resp + rlen + 0, 0xC00Cu); /* pointer to QNAME at offset 12 */
        wr_be16(resp + rlen + 2, 1);       /* TYPE A */
        wr_be16(resp + rlen + 4, 1);       /* CLASS IN */
        wr_be32(resp + rlen + 6, 60);      /* TTL 60s */
        wr_be16(resp + rlen + 10, 4);      /* RDLENGTH 4 */
        wr_be32(resp + rlen + 12, ans_ip);
        rlen += 16;
    }
    nat_send_udp(e, dst_ip, dst_port, src_ip, src_port, resp, rlen);
}

static eth_nat_udp_t *nat_find_udp(mod_eth_t *e, uint32_t gip, uint16_t gport,
                                   uint32_t rip, uint16_t rport) {
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        eth_nat_udp_t *s = &e->nat_udp[i];
        if (s->active && s->guest_ip == gip && s->guest_port == gport &&
            s->remote_ip == rip && s->remote_port == rport) {
            return s;
        }
    }
    int slot = 0;
    uint64_t oldest = UINT64_MAX;
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        if (!e->nat_udp[i].active) { slot = i; break; }
        if (e->nat_udp[i].last_tick < oldest) {
            oldest = e->nat_udp[i].last_tick;
            slot = i;
        }
    }
    eth_nat_udp_t *s = &e->nat_udp[slot];
    if (s->active && s->fd >= 0) close(s->fd);
    memset(s, 0, sizeof(*s));
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return NULL;
    set_nonblock(fd);
    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = INADDR_ANY;
    bind_addr.sin_port = 0;
    if (bind(fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        close(fd);
        return NULL;
    }
    s->active = 1;
    s->fd = fd;
    s->guest_ip = gip;
    s->guest_port = gport;
    s->remote_ip = rip;
    s->remote_port = rport;
    s->last_tick = e->nat_tick;
    return s;
}

static void nat_handle_udp(mod_eth_t *e, uint32_t src_ip, uint32_t dst_ip,
                           const uint8_t *udp, size_t len) {
    if (len < 8) return;
    uint16_t src_port = rd_be16(udp + 0);
    uint16_t dst_port = rd_be16(udp + 2);
    uint16_t ulen     = rd_be16(udp + 4);
    if (ulen < 8 || ulen > len) return;
    const uint8_t *payload = udp + 8;
    size_t plen = (size_t)(ulen - 8);

    /* Built-in DNS responder */
    if ((dst_ip == NAT_GW_IP || dst_ip == NAT_DNS_IP) && dst_port == 53) {
        nat_handle_dns(e, src_ip, src_port, dst_ip, dst_port, payload, plen);
        return;
    }
    /* Built-in UDP echo service on 10.0.2.3:7 */
    if (dst_ip == NAT_DNS_IP && dst_port == 7) {
        nat_send_udp(e, dst_ip, dst_port, src_ip, src_port, payload, plen);
        return;
    }

    eth_nat_udp_t *s = nat_find_udp(e, src_ip, src_port, dst_ip, dst_port);
    if (!s) return;
    s->last_tick = e->nat_tick;

    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(translate_ip(dst_ip));
    to.sin_port = htons(dst_port);
    (void)sendto(s->fd, payload, plen, 0, (struct sockaddr *)&to, sizeof(to));
}

static void nat_close_tcp(eth_nat_tcp_t *s) {
    if (s->fd >= 0) close(s->fd);
    memset(s, 0, sizeof(*s));
    s->fd = -1;
}

static eth_nat_tcp_t *nat_lookup_tcp(mod_eth_t *e, uint32_t gip, uint16_t gport,
                                     uint32_t rip, uint16_t rport) {
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        eth_nat_tcp_t *s = &e->nat_tcp[i];
        if (s->active && s->guest_ip == gip && s->guest_port == gport &&
            s->remote_ip == rip && s->remote_port == rport) {
            return s;
        }
    }
    return NULL;
}

static eth_nat_tcp_t *nat_alloc_tcp(mod_eth_t *e) {
    int slot = 0;
    uint64_t oldest = UINT64_MAX;
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        if (!e->nat_tcp[i].active) { slot = i; break; }
        if (e->nat_tcp[i].last_tick < oldest) {
            oldest = e->nat_tcp[i].last_tick;
            slot = i;
        }
    }
    eth_nat_tcp_t *s = &e->nat_tcp[slot];
    nat_close_tcp(s);
    return s;
}

static void nat_handle_tcp(mod_eth_t *e, uint32_t src_ip, uint32_t dst_ip,
                           const uint8_t *tcp, size_t len) {
    if (len < 20) return;
    uint16_t src_port = rd_be16(tcp + 0);
    uint16_t dst_port = rd_be16(tcp + 2);
    uint32_t seq      = rd_be32(tcp + 4);
    uint32_t ack      = rd_be32(tcp + 8);
    uint8_t  hdr_len  = (uint8_t)(((tcp[12] >> 4) & 0x0Fu) * 4u);
    uint8_t  flags    = tcp[13];
    uint16_t win      = rd_be16(tcp + 14);
    if (hdr_len < 20 || hdr_len > len) return;
    const uint8_t *payload = tcp + hdr_len;
    size_t plen = len - hdr_len;

    eth_nat_tcp_t *s = nat_lookup_tcp(e, src_ip, src_port, dst_ip, dst_port);

    if (flags & TCP_RST) {
        if (s) nat_close_tcp(s);
        return;
    }

    if (flags & TCP_SYN) {
        if (s && s->state == TCP_ST_INBOUND && (flags & TCP_ACK) && ack == s->seq_srv) {
            s->ack_cli = seq + 1u;
            s->last_guest_ack = ack;
            s->guest_win = win;
            s->state = TCP_ST_ESTABLISHED;
            s->last_tick = e->nat_tick;
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         s->seq_srv, s->ack_cli, TCP_ACK, NULL, 0);
            return;
        }
        if (s && s->state != TCP_ST_CLOSED) {
            /* Duplicate SYN: re-send SYN-ACK if already established */
            if (s->state == TCP_ST_ESTABLISHED) {
                nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                             s->seq_srv - 1u, s->ack_cli, TCP_SYN | TCP_ACK, NULL, 0);
            }
            return;
        }
        s = nat_alloc_tcp(e);
        s->active = 1;
        s->guest_ip = src_ip;
        s->guest_port = src_port;
        s->remote_ip = dst_ip;
        s->remote_port = dst_port;
        s->ack_cli = seq + 1u;
        s->seq_srv = 0x51000000u + (uint32_t)(++e->nat_ip_id * 4096u);
        s->last_guest_ack = s->seq_srv;
        s->guest_win = (win > 0) ? win : 1024u;
        s->last_tick = e->nat_tick;

        /* Virtual services on 10.0.2.3 */
        if (dst_ip == NAT_DNS_IP && (dst_port == 7 || dst_port == 80)) {
            s->virt_kind = (dst_port == 7) ? 1 : 2;
            s->fd = -1;
            s->state = TCP_ST_ESTABLISHED;
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         s->seq_srv, s->ack_cli, TCP_SYN | TCP_ACK, NULL, 0);
            s->seq_srv += 1u;
            return;
        }

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) {
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         0, seq + 1u, TCP_RST | TCP_ACK, NULL, 0);
            nat_close_tcp(s);
            return;
        }
        set_nonblock(fd);
        struct sockaddr_in dst_addr;
        memset(&dst_addr, 0, sizeof(dst_addr));
        dst_addr.sin_family = AF_INET;
        dst_addr.sin_addr.s_addr = htonl(translate_ip(dst_ip));
        dst_addr.sin_port = htons(dst_port);

        int rc = connect(fd, (struct sockaddr *)&dst_addr, sizeof(dst_addr));
        if (rc == 0) {
            s->fd = fd;
            s->state = TCP_ST_ESTABLISHED;
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         s->seq_srv, s->ack_cli, TCP_SYN | TCP_ACK, NULL, 0);
            s->seq_srv += 1u;
        } else if (errno == EINPROGRESS) {
            s->fd = fd;
            s->state = TCP_ST_CONNECTING;
        } else {
            close(fd);
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         0, seq + 1u, TCP_RST | TCP_ACK, NULL, 0);
            nat_close_tcp(s);
        }
        return;
    }

    if (!s) {
        if (flags & TCP_ACK) {
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         ack, seq, TCP_RST, NULL, 0);
        }
        return;
    }
    s->last_tick = e->nat_tick;
    if (flags & TCP_ACK) {
        if ((int32_t)(ack - s->last_guest_ack) >= 0) {
            s->last_guest_ack = ack;
        }
        s->guest_win = win;
    }

    if (plen > 0 && s->state == TCP_ST_ESTABLISHED) {
        /* Simple in-order handling */
        if (seq == s->ack_cli) {
            s->ack_cli += (uint32_t)plen;
            if (s->virt_kind == 1) {
                /* Echo service: ACK + echo payload back */
                nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                             s->seq_srv, s->ack_cli, TCP_PSH | TCP_ACK, payload, plen);
                s->seq_srv += (uint32_t)plen;
            } else if (s->virt_kind == 2) {
                /* Virtual HTTP server */
                nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                             s->seq_srv, s->ack_cli, TCP_ACK, NULL, 0);
                if (!s->http_sent) {
                    static const char http_resp[] =
                        "HTTP/1.0 200 OK\r\n"
                        "Content-Type: text/plain\r\n"
                        "Connection: close\r\n"
                        "\r\n"
                        "Hello from MAYN Virtual Network!\n";
                    size_t rlen = sizeof(http_resp) - 1;
                    nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                                 s->seq_srv, s->ack_cli, TCP_PSH | TCP_ACK,
                                 (const uint8_t *)http_resp, rlen);
                    s->seq_srv += (uint32_t)rlen;
                    nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                                 s->seq_srv, s->ack_cli, TCP_FIN | TCP_ACK, NULL, 0);
                    s->seq_srv += 1u;
                    s->http_sent = 1;
                    s->state = TCP_ST_FIN_WAIT;
                }
            } else if (s->fd >= 0) {
                (void)safe_send(s->fd, payload, plen);
                nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                             s->seq_srv, s->ack_cli, TCP_ACK, NULL, 0);
            }
        } else {
            /* Re-ACK expected sequence */
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         s->seq_srv, s->ack_cli, TCP_ACK, NULL, 0);
        }
    }

    if (flags & TCP_FIN) {
        if (seq + (uint32_t)plen == s->ack_cli) {
            s->ack_cli += 1u;
        }
        if (s->state == TCP_ST_FIN_WAIT) {
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         s->seq_srv, s->ack_cli, TCP_ACK, NULL, 0);
            nat_close_tcp(s);
        } else {
            nat_send_tcp(e, dst_ip, dst_port, src_ip, src_port,
                         s->seq_srv, s->ack_cli, TCP_FIN | TCP_ACK, NULL, 0);
            s->seq_srv += 1u;
            nat_close_tcp(s);
        }
    }
}

static void nat_handle_tx(mod_eth_t *e, const uint8_t *frame, size_t len) {
    if (len < 14) { e->drop_cnt++; return; }
    memcpy(e->guest_mac, frame + 6, 6);
    e->guest_mac_valid = 1;

    uint16_t eth_type = rd_be16(frame + 12);
    const uint8_t *pay = frame + 14;
    size_t plen = len - 14;

    if (eth_type == ETH_TYPE_ARP) {
        nat_handle_arp(e, pay, plen);
        return;
    }
    if (eth_type == ETH_TYPE_IPV4) {
        if (plen < 20) return;
        if ((pay[0] >> 4) != 4) return;
        size_t ihl = (size_t)(pay[0] & 0x0Fu) * 4u;
        uint16_t tot = rd_be16(pay + 2);
        if (ihl < 20 || ihl > plen || tot < ihl) return;
        if (tot > plen) tot = (uint16_t)plen;
        uint8_t  proto  = pay[9];
        uint32_t src_ip = rd_be32(pay + 12);
        uint32_t dst_ip = rd_be32(pay + 16);
        const uint8_t *l4 = pay + ihl;
        size_t l4_len = (size_t)(tot - ihl);

        if (proto == IP_PROTO_ICMP) nat_handle_icmp(e, src_ip, dst_ip, l4, l4_len);
        else if (proto == IP_PROTO_UDP) nat_handle_udp(e, src_ip, dst_ip, l4, l4_len);
        else if (proto == IP_PROTO_TCP) nat_handle_tcp(e, src_ip, dst_ip, l4, l4_len);
    }
}

void mod_eth_init(mod_eth_t *e, const char *mode_spec) {
    memset(e, 0, sizeof(*e));
    e->udp_fd = -1;
    for (int i = 0; i < ETH_FORWARD_MAX; i++) e->forward_fd[i] = -1;
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        e->nat_udp[i].fd = -1;
        e->nat_tcp[i].fd = -1;
    }
    e->ctrl = ETH_CTRL_ENABLE;
    e->mac[0] = 0x02;
    e->mac[1] = 0x4D; /* 'M' */
    e->mac[2] = 0x41; /* 'A' */
    e->mac[3] = 0x59; /* 'Y' */
    e->mac[4] = 0x4E; /* 'N' */
    e->mac[5] = 0x01;

    (void)signal(SIGPIPE, SIG_IGN);

    /* Explicit loopback-only inbound mappings: nat:2323:23,2222:22.
     * The virtual guest address is the default 10.0.2.15. */
    if (mode_spec && strncmp(mode_spec, "nat:", 4) == 0) {
        const char *p = mode_spec + 4;
        e->mode = ETH_MODE_NAT;
        while (*p && e->forward_count < ETH_FORWARD_MAX) {
            char *end;
            unsigned long host = strtoul(p, &end, 10);
            if (end == p || *end != ':' || host == 0 || host > 65535) goto bad_forward;
            p = end + 1;
            unsigned long guest = strtoul(p, &end, 10);
            if (end == p || (*end && *end != ',') || guest == 0 || guest > 65535) goto bad_forward;
            int fd = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
            if (fd < 0) goto bad_forward;
            struct sockaddr_in a;
            memset(&a, 0, sizeof(a)); a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(HOST_LOOP); a.sin_port = htons((uint16_t)host);
            (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
            if (bind(fd, (struct sockaddr *)&a, sizeof(a)) < 0 || listen(fd, 4) < 0) { close(fd); goto bad_forward; }
            set_nonblock(fd);
            int i = e->forward_count++;
            e->forward_fd[i] = fd; e->forward_port[i] = (uint16_t)guest;
            p = *end ? end + 1 : end;
        }
        if (*p || !e->forward_count || p[-1] == ',') goto bad_forward;
        return;
    bad_forward:
        fprintf(stderr, "mod_eth: cannot create forwarding '%s' (expected nat:hostport:guestport[,hostport:guestport])\n", mode_spec);
        for (int i = 0; i < e->forward_count; i++) { close(e->forward_fd[i]); e->forward_fd[i] = -1; }
        e->forward_count = 0;
        e->mode = ETH_MODE_NONE;
        return;
    }

    if (!mode_spec || mode_spec[0] == '\0' || strcmp(mode_spec, "nat") == 0) {
        e->mode = ETH_MODE_NAT;
        return;
    }
    if (strcmp(mode_spec, "none") == 0) {
        e->mode = ETH_MODE_NONE;
        return;
    }
    if (strcmp(mode_spec, "loopback") == 0) {
        e->mode = ETH_MODE_LOOPBACK;
        e->ctrl |= ETH_CTRL_LOOPBACK;
        return;
    }
    if (strncmp(mode_spec, "udp:", 4) == 0) {
        char buf[256];
        strncpy(buf, mode_spec + 4, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        char *p1 = strchr(buf, ':');
        char *p2 = p1 ? strchr(p1 + 1, ':') : NULL;
        if (!p1 || !p2) {
            fprintf(stderr, "mod_eth: invalid udp spec '%s' (expected udp:lport:host:rport)\n", mode_spec);
            e->mode = ETH_MODE_LOOPBACK;
            return;
        }
        *p1++ = '\0';
        *p2++ = '\0';
        uint16_t lport = (uint16_t)strtoul(buf, NULL, 10);
        uint16_t rport = (uint16_t)strtoul(p2, NULL, 10);
        struct in_addr ia;
        if (inet_pton(AF_INET, p1, &ia) != 1) {
            struct addrinfo hints, *res = NULL;
            memset(&hints, 0, sizeof(hints));
            hints.ai_family = AF_INET;
            if (getaddrinfo(p1, NULL, &hints, &res) == 0 && res) {
                ia = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
                freeaddrinfo(res);
            } else {
                ia.s_addr = htonl(HOST_LOOP);
            }
        }
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) {
            perror("mod_eth udp socket");
            e->mode = ETH_MODE_LOOPBACK;
            return;
        }
        int reuse = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        set_nonblock(fd);
        struct sockaddr_in local_addr;
        memset(&local_addr, 0, sizeof(local_addr));
        local_addr.sin_family = AF_INET;
        local_addr.sin_addr.s_addr = INADDR_ANY;
        local_addr.sin_port = htons(lport);
        if (bind(fd, (struct sockaddr *)&local_addr, sizeof(local_addr)) < 0) {
            perror("mod_eth udp bind");
            close(fd);
            e->mode = ETH_MODE_LOOPBACK;
            return;
        }
        e->udp_fd = fd;
        e->peer_ip = ntohl(ia.s_addr);
        e->peer_port = rport;
        e->mode = ETH_MODE_UDP;
        return;
    }

    fprintf(stderr, "mod_eth: unknown mode '%s', defaulting to nat\n", mode_spec);
    e->mode = ETH_MODE_NAT;
}

void mod_eth_close(mod_eth_t *e) {
    for (int i = 0; i < e->forward_count; i++) {
        if (e->forward_fd[i] >= 0) close(e->forward_fd[i]);
        e->forward_fd[i] = -1;
    }
    e->forward_count = 0;
    if (e->udp_fd >= 0) {
        close(e->udp_fd);
        e->udp_fd = -1;
    }
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        if (e->nat_udp[i].active && e->nat_udp[i].fd >= 0) {
            close(e->nat_udp[i].fd);
            e->nat_udp[i].fd = -1;
            e->nat_udp[i].active = 0;
        }
        if (e->nat_tcp[i].active) {
            nat_close_tcp(&e->nat_tcp[i]);
        }
    }
}

void mod_eth_poll(mod_eth_t *e) {
    if (e->mode == ETH_MODE_UDP && e->udp_fd >= 0) {
        uint8_t buf[ETH_MAX_FRAME];
        for (int n = 0; n < 8; n++) {
            ssize_t r = recvfrom(e->udp_fd, buf, sizeof(buf), 0, NULL, NULL);
            if (r <= 0) break;
            rx_enqueue(e, buf, (size_t)r);
        }
        return;
    }
    if (e->mode != ETH_MODE_NAT) return;
    e->nat_tick++;

    for (int i = 0; i < e->forward_count; i++) {
        struct sockaddr_in a;
        socklen_t alen = sizeof(a);
        int fd = accept(e->forward_fd[i], (struct sockaddr *)&a, &alen);
        if (fd < 0) continue;
        /* Do not evict an existing connection to admit an inbound one. */
        eth_nat_tcp_t *s = NULL;
        for (int j = 0; j < ETH_NAT_SLOTS; j++) if (!e->nat_tcp[j].active) { s = &e->nat_tcp[j]; break; }
        if (!s) { close(fd); continue; }
        memset(s, 0, sizeof(*s)); set_nonblock(fd);
        s->active = 1; s->fd = fd; s->state = TCP_ST_INBOUND;
        s->guest_ip = 0x0A00020Fu; s->guest_port = e->forward_port[i];
        s->remote_ip = NAT_GW_IP; s->remote_port = ntohs(a.sin_port);
        s->seq_srv = 0x51000000u + (uint32_t)(++e->nat_ip_id * 4096u);
        s->last_tick = nat_now_ms(); /* until inbound SYN is acknowledged */
        nat_send_tcp(e, s->remote_ip, s->remote_port, s->guest_ip, s->guest_port,
                     s->seq_srv, 0, TCP_SYN, NULL, 0);
        s->seq_srv++;
    }

    /* Poll UDP NAT sockets */
    uint8_t buf[1472];
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        eth_nat_udp_t *s = &e->nat_udp[i];
        if (!s->active || s->fd < 0) continue;
        ssize_t r = recvfrom(s->fd, buf, sizeof(buf), 0, NULL, NULL);
        if (r > 0) {
            s->last_tick = e->nat_tick;
            nat_send_udp(e, s->remote_ip, s->remote_port,
                         s->guest_ip, s->guest_port, buf, (size_t)r);
        }
    }

    /* Poll TCP NAT sockets (pace to 512B and only when RX queue is empty so guest ring never overflows) */
    uint8_t tbuf[512];
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        eth_nat_tcp_t *s = &e->nat_tcp[i];
        if (!s->active || s->virt_kind != 0 || s->fd < 0) continue;

        if (s->state == TCP_ST_INBOUND) {
            uint8_t byte;
            ssize_t r = recv(s->fd, &byte, 1, MSG_PEEK);
            if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK) ||
                nat_now_ms() - s->last_tick > 10000u) nat_close_tcp(s);
            continue;
        }

        if (s->state == TCP_ST_CONNECTING) {
            int err = 0;
            socklen_t elen = sizeof(err);
            fd_set wfds;
            struct timeval tv = {0, 0};
            FD_ZERO(&wfds);
            FD_SET(s->fd, &wfds);
            if (select(s->fd + 1, NULL, &wfds, NULL, &tv) > 0) {
                if (getsockopt(s->fd, SOL_SOCKET, SO_ERROR, &err, &elen) == 0 && err == 0) {
                    s->state = TCP_ST_ESTABLISHED;
                    nat_send_tcp(e, s->remote_ip, s->remote_port,
                                 s->guest_ip, s->guest_port,
                                 s->seq_srv, s->ack_cli, TCP_SYN | TCP_ACK, NULL, 0);
                    s->seq_srv += 1u;
                } else {
                    nat_send_tcp(e, s->remote_ip, s->remote_port,
                                 s->guest_ip, s->guest_port,
                                 0, s->ack_cli, TCP_RST | TCP_ACK, NULL, 0);
                    nat_close_tcp(s);
                }
            }
            continue;
        }

        if (s->state == TCP_ST_ESTABLISHED && e->rx_count == 0) {
            int32_t in_flight = (int32_t)(s->seq_srv - s->last_guest_ack);
            int32_t win_avail = (int32_t)s->guest_win - in_flight;
            if (win_avail <= 0) continue;
            size_t cap = (size_t)((win_avail < (int32_t)sizeof(tbuf)) ? win_avail : (int32_t)sizeof(tbuf));
            ssize_t r = recv(s->fd, tbuf, cap, 0);
            if (r > 0) {
                s->last_tick = e->nat_tick;
                nat_send_tcp(e, s->remote_ip, s->remote_port,
                             s->guest_ip, s->guest_port,
                             s->seq_srv, s->ack_cli, TCP_PSH | TCP_ACK,
                             tbuf, (size_t)r);
                s->seq_srv += (uint32_t)r;
            } else if (r == 0) {
                nat_send_tcp(e, s->remote_ip, s->remote_port,
                             s->guest_ip, s->guest_port,
                             s->seq_srv, s->ack_cli, TCP_FIN | TCP_ACK, NULL, 0);
                s->seq_srv += 1u;
                s->state = TCP_ST_FIN_WAIT;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                nat_send_tcp(e, s->remote_ip, s->remote_port,
                             s->guest_ip, s->guest_port,
                             s->seq_srv, s->ack_cli, TCP_RST | TCP_ACK, NULL, 0);
                nat_close_tcp(s);
            }
        }
    }
}

static void mod_eth_wait_host(mod_eth_t *e, int timeout_us) {
    if (e->mode != ETH_MODE_NAT || e->rx_count > 0) return;
    fd_set rfds, wfds;
    FD_ZERO(&rfds);
    FD_ZERO(&wfds);
    int maxfd = -1;
    for (int i = 0; i < e->forward_count; i++) {
        int fd = e->forward_fd[i];
        if (fd >= 0 && fd < FD_SETSIZE) { FD_SET(fd, &rfds); if (fd > maxfd) maxfd = fd; }
    }
    for (int i = 0; i < ETH_NAT_SLOTS; i++) {
        eth_nat_udp_t *u = &e->nat_udp[i];
        if (u->active && u->fd >= 0 && u->fd < FD_SETSIZE) {
            FD_SET(u->fd, &rfds);
            if (u->fd > maxfd) maxfd = u->fd;
        }
        eth_nat_tcp_t *t = &e->nat_tcp[i];
        if (t->active && t->virt_kind == 0 && t->fd >= 0 && t->fd < FD_SETSIZE) {
            if (t->state == TCP_ST_CONNECTING) {
                FD_SET(t->fd, &wfds);
                if (t->fd > maxfd) maxfd = t->fd;
            } else if (t->state == TCP_ST_ESTABLISHED) {
                int32_t in_flight = (int32_t)(t->seq_srv - t->last_guest_ack);
                int32_t win_avail = (int32_t)t->guest_win - in_flight;
                if (win_avail > 0) {
                    FD_SET(t->fd, &rfds);
                    if (t->fd > maxfd) maxfd = t->fd;
                }
            }
        }
    }
    if (maxfd < 0) return;
    struct timeval tv;
    tv.tv_sec = timeout_us / 1000000;
    tv.tv_usec = timeout_us % 1000000;
    (void)select(maxfd + 1, &rfds, &wfds, NULL, &tv);
    mod_eth_poll(e);
}

bus_status_t mod_eth_read(mod_eth_t *e, mayn_word_t offset, mayn_word_t *val) {
    uint32_t off = (uint32_t)offset;
    if (off == ETH_REG_STATUS) {
        uint32_t st = ETH_STAT_TX_READY;
        if (e->mode != ETH_MODE_NONE) st |= ETH_STAT_LINK_UP;
        if (e->rx_count > 0) st |= ETH_STAT_RX_READY;
        if (e->ctrl & ETH_CTRL_LOOPBACK) st |= ETH_STAT_LOOPBACK;
        st |= ((e->rx_count & 0xFFu) << 8);
        *val = (mayn_word_t)st;
        return BUS_OK;
    }
    if (off == ETH_REG_CTRL)     { *val = (mayn_word_t)e->ctrl; return BUS_OK; }
    if (off == ETH_REG_TX_LEN)   { *val = (mayn_word_t)e->tx_len; return BUS_OK; }
    if (off == ETH_REG_RX_LEN)   {
        *val = (e->rx_count > 0) ? (mayn_word_t)e->rx_len[e->rx_tail] : 0;
        return BUS_OK;
    }
    if (off == ETH_REG_MAC_LO) {
        *val = (mayn_word_t)rd_be32(e->mac + 2);
        return BUS_OK;
    }
    if (off == ETH_REG_MAC_HI) {
        *val = (mayn_word_t)rd_be16(e->mac + 0);
        return BUS_OK;
    }
    if (off == ETH_REG_TX_CNT)   { *val = (mayn_word_t)e->tx_cnt; return BUS_OK; }
    if (off == ETH_REG_RX_CNT)   { *val = (mayn_word_t)e->rx_cnt; return BUS_OK; }
    if (off == ETH_REG_DROP_CNT) { *val = (mayn_word_t)e->drop_cnt; return BUS_OK; }

    if (off >= ETH_TX_BUF_BASE && off < ETH_TX_BUF_BASE + ETH_BUF_WORDS) {
        uint32_t w = off - ETH_TX_BUF_BASE;
        *val = (mayn_word_t)rd_be32(e->tx_buf + w * 4u);
        return BUS_OK;
    }
    if (off >= ETH_RX_BUF_BASE && off < ETH_RX_BUF_BASE + ETH_BUF_WORDS) {
        if (e->rx_count == 0) { *val = 0; return BUS_OK; }
        uint32_t w = off - ETH_RX_BUF_BASE;
        *val = (mayn_word_t)rd_be32(e->rx_buf[e->rx_tail] + w * 4u);
        return BUS_OK;
    }
    *val = 0;
    return BUS_OK;
}

bus_status_t mod_eth_write(mod_eth_t *e, mayn_word_t offset, mayn_word_t val) {
    uint32_t off = (uint32_t)offset;
    uint32_t v = (uint32_t)val;

    if (off == ETH_REG_CTRL) {
        e->ctrl = v & 0x0Fu;
        return BUS_OK;
    }
    if (off == ETH_REG_TX_LEN) {
        if (v > ETH_MAX_FRAME) v = ETH_MAX_FRAME;
        e->tx_len = v;
        return BUS_OK;
    }
    if (off == ETH_REG_MAC_LO) {
        wr_be32(e->mac + 2, v);
        return BUS_OK;
    }
    if (off == ETH_REG_MAC_HI) {
        wr_be16(e->mac + 0, (uint16_t)(v & 0xFFFFu));
        return BUS_OK;
    }
    if (off == ETH_REG_CMD) {
        if (v == ETH_CMD_TX_SEND) {
            if ((e->ctrl & ETH_CTRL_ENABLE) && e->tx_len >= 14 && e->tx_len <= ETH_MAX_FRAME) {
                e->tx_cnt++;
                if ((e->ctrl & ETH_CTRL_LOOPBACK) || e->mode == ETH_MODE_LOOPBACK) {
                    rx_enqueue(e, e->tx_buf, e->tx_len);
                } else if (e->mode == ETH_MODE_UDP && e->udp_fd >= 0) {
                    struct sockaddr_in to;
                    memset(&to, 0, sizeof(to));
                    to.sin_family = AF_INET;
                    to.sin_addr.s_addr = htonl(e->peer_ip);
                    to.sin_port = htons(e->peer_port);
                    (void)sendto(e->udp_fd, e->tx_buf, e->tx_len, 0,
                                 (struct sockaddr *)&to, sizeof(to));
                } else if (e->mode == ETH_MODE_NAT) {
                    nat_handle_tx(e, e->tx_buf, e->tx_len);
                }
            } else {
                e->drop_cnt++;
            }
        } else if (v == ETH_CMD_RX_POP) {
            if (e->rx_count > 0) {
                e->rx_tail = (e->rx_tail + 1u) % ETH_RX_RING;
                e->rx_count--;
            }
        } else if (v == ETH_CMD_RX_FLUSH) {
            e->rx_head = 0;
            e->rx_tail = 0;
            e->rx_count = 0;
        } else if (v == ETH_CMD_POLL_WAIT) {
            mod_eth_wait_host(e, 1000);
        }
        return BUS_OK;
    }
    if (off >= ETH_TX_BUF_BASE && off < ETH_TX_BUF_BASE + ETH_BUF_WORDS) {
        uint32_t w = off - ETH_TX_BUF_BASE;
        wr_be32(e->tx_buf + w * 4u, v);
        return BUS_OK;
    }
    return BUS_OK;
}
