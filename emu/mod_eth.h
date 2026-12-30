#ifndef MOD_ETH_H
#define MOD_ETH_H

#include "mayn_types.h"
#include <stdint.h>

#define ETH_MAX_FRAME    1536
#define ETH_BUF_WORDS    (ETH_MAX_FRAME / 4) /* 384 words = 1536 bytes */
#define ETH_RX_RING      32
#define ETH_NAT_SLOTS    16
#define ETH_FORWARD_MAX  8

#define ETH_MODE_NONE     0
#define ETH_MODE_NAT      1
#define ETH_MODE_LOOPBACK 2
#define ETH_MODE_UDP      3

#define ETH_REG_STATUS    0x00
#define ETH_REG_CTRL      0x01
#define ETH_REG_CMD       0x02
#define ETH_REG_TX_LEN    0x03
#define ETH_REG_RX_LEN    0x04
#define ETH_REG_MAC_LO    0x05
#define ETH_REG_MAC_HI    0x06
#define ETH_REG_TX_CNT    0x07
#define ETH_REG_RX_CNT    0x08
#define ETH_REG_DROP_CNT  0x09

#define ETH_TX_BUF_BASE   0x100
#define ETH_RX_BUF_BASE   0x300

#define ETH_STAT_LINK_UP  (1u << 0)
#define ETH_STAT_RX_READY (1u << 1)
#define ETH_STAT_TX_READY (1u << 2)
#define ETH_STAT_LOOPBACK (1u << 3)

#define ETH_CTRL_ENABLE   (1u << 0)
#define ETH_CTRL_PROMISC  (1u << 1)
#define ETH_CTRL_LOOPBACK (1u << 2)
#define ETH_CTRL_IRQ_EN   (1u << 3)

#define ETH_CMD_TX_SEND   1u
#define ETH_CMD_RX_POP    2u
#define ETH_CMD_RX_FLUSH  3u
#define ETH_CMD_POLL_WAIT 4u

typedef struct {
    int      active;
    int      fd;
    uint32_t guest_ip;
    uint16_t guest_port;
    uint32_t remote_ip;
    uint16_t remote_port;
    uint64_t last_tick;
} eth_nat_udp_t;

typedef struct {
    int      active;
    int      virt_kind; /* 0 = host proxy, 1 = echo:7, 2 = http:80 */
    int      state;     /* 0=CLOSED, 1=CONNECTING, 2=ESTABLISHED, 3=FIN_WAIT */
    int      fd;
    uint32_t guest_ip;
    uint16_t guest_port;
    uint32_t remote_ip;
    uint16_t remote_port;
    uint32_t seq_srv;   /* next seq we send */
    uint32_t ack_cli;   /* next seq we expect from guest */
    uint32_t last_guest_ack;
    uint16_t guest_win;
    int      http_sent;
    uint64_t last_tick;
} eth_nat_tcp_t;

typedef struct {
    int      mode;
    uint32_t ctrl;
    uint32_t tx_len;
    uint8_t  mac[6];
    uint8_t  guest_mac[6];
    int      guest_mac_valid;
    uint32_t tx_cnt;
    uint32_t rx_cnt;
    uint32_t drop_cnt;

    uint8_t  tx_buf[ETH_MAX_FRAME];
    uint8_t  rx_buf[ETH_RX_RING][ETH_MAX_FRAME];
    uint16_t rx_len[ETH_RX_RING];
    uint32_t rx_head;
    uint32_t rx_tail;
    uint32_t rx_count;

    /* UDP L2 peer backend */
    int      udp_fd;
    uint32_t peer_ip;
    uint16_t peer_port;

    /* User-mode NAT backend */
    uint32_t      nat_ip_id;
    uint64_t      nat_tick;
    eth_nat_udp_t nat_udp[ETH_NAT_SLOTS];
    eth_nat_tcp_t nat_tcp[ETH_NAT_SLOTS];
    int forward_fd[ETH_FORWARD_MAX];
    uint16_t forward_port[ETH_FORWARD_MAX];
    int forward_count;
} mod_eth_t;

void mod_eth_init(mod_eth_t *e, const char *mode_spec);
void mod_eth_close(mod_eth_t *e);
void mod_eth_poll(mod_eth_t *e);
bus_status_t mod_eth_read(mod_eth_t *e, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_eth_write(mod_eth_t *e, mayn_word_t offset, mayn_word_t val);

#endif
