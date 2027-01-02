#ifndef MAYN_MOD_SPI_SD_DEV_H
#define MAYN_MOD_SPI_SD_DEV_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    FILE    *fp;
    uint8_t      state;   /* 0=IDLE, 1=CMD, 2=RESP, 3=DATA_WAIT, 4=DATA_RX, 5=DATA_CRC */
    uint8_t      next_state;   /* 0=IDLE, 1=CMD, 2=RESP, 3=DATA_WAIT, 4=DATA_RX, 5=DATA_CRC */
    uint8_t      multi;
    uint8_t  cmd_buf[6];
    uint8_t      cmd_idx;
    uint8_t      is_acmd;
    uint32_t cur_lba;
    uint8_t  tx_q[520];
    int      tx_len, tx_pos;
    uint8_t  sec_buf[512];
    int      rx_pos;
} sd_spi_dev_t;

static inline void sd_spi_dev_init(sd_spi_dev_t *d, const char *path) {
    memset(d, 0, sizeof(*d));
    if (!path) return;
    d->fp = fopen(path, "r+b");
    if (!d->fp) d->fp = fopen(path, "w+b");
    if (!d->fp) perror(path);
}

static inline void sd_spi_dev_close(sd_spi_dev_t *d) {
    if (d->fp) { fclose(d->fp); d->fp = NULL; }
}

static inline void sd_q(sd_spi_dev_t *d, uint8_t b) {
    if (d->tx_len < (int)sizeof(d->tx_q)) d->tx_q[d->tx_len++] = b;
}

static inline uint8_t sd_spi_dev_xfer(void *ctx, uint8_t tx, int cs_n) {
    sd_spi_dev_t *d = (sd_spi_dev_t *)ctx;
    if (cs_n) {
        d->state = 0;
        d->next_state = 0;
        d->multi = 0;
        d->cmd_idx = 0;
        d->tx_len = 0;
        d->tx_pos = 0;
        return 0xFF;
    }

    if (d->state == 2) { /* RESP */
        /* Allow CMD12 to interrupt a CMD18 multi-block stream at any time */
        if (d->multi == 18 && d->cmd_idx == 0 && (tx & 0xC0) == 0x40) {
            d->cmd_buf[d->cmd_idx++] = tx;
            d->state = 1;
            d->multi = 0;
            return 0xFF;
        }
        uint8_t out = (d->tx_pos < d->tx_len) ? d->tx_q[d->tx_pos++] : 0xFF;
        if (d->tx_pos >= d->tx_len) {
            if (d->multi == 18) {
                d->cur_lba++;
                memset(d->sec_buf, 0, sizeof(d->sec_buf));
                if (d->fp && fseek(d->fp, (long)d->cur_lba * 512L, SEEK_SET) == 0)
                    (void)fread(d->sec_buf, 1, 512, d->fp);
                d->tx_len = 0; d->tx_pos = 0;
                sd_q(d, 0xFE);
                for (int i = 0; i < 512; i++) sd_q(d, d->sec_buf[i]);
                sd_q(d, 0xFF); sd_q(d, 0xFF);
                d->state = 2;
            } else {
                d->state = d->next_state;
                d->next_state = 0;
            }
        }
        return out;
    }

    if (d->state == 3) { /* DATA_WAIT */
        if (d->multi == 25 && tx == 0xFD) {
            d->multi = 0;
            d->state = 0;
            return 0xFF;
        }
        if (tx == 0xFE || (d->multi == 25 && tx == 0xFC)) {
            d->rx_pos = 0;
            d->state = 4;
        }
        return 0xFF;
    }
    if (d->state == 4) { /* DATA_RX */
        d->sec_buf[d->rx_pos++] = tx;
        if (d->rx_pos >= 512) {
            if (d->fp && fseek(d->fp, (long)d->cur_lba * 512L, SEEK_SET) == 0) {
                (void)fwrite(d->sec_buf, 1, 512, d->fp);
                fflush(d->fp);
            }
            d->rx_pos = 0;
            d->state = 5;
        }
        return 0xFF;
    }
    if (d->state == 5) { /* DATA_CRC */
        if (++d->rx_pos >= 2) {
            d->tx_len = 0; d->tx_pos = 0;
            sd_q(d, 0x05); /* Data accepted */
            sd_q(d, 0xFF); /* Ready */
            d->state = 2;
            if (d->multi == 25) {
                d->cur_lba++;
                d->next_state = 3;
            } else {
                d->next_state = 0;
            }
        }
        return 0xFF;
    }

    if (d->cmd_idx == 0 && (tx & 0xC0) == 0x40) {
        d->cmd_buf[d->cmd_idx++] = tx;
        d->state = 1;
    } else if (d->state == 1) {
        d->cmd_buf[d->cmd_idx++] = tx;
        if (d->cmd_idx >= 6) {
            uint8_t cmd = d->cmd_buf[0] & 0x3F;
            uint32_t arg = ((uint32_t)d->cmd_buf[1] << 24) |
                           ((uint32_t)d->cmd_buf[2] << 16) |
                           ((uint32_t)d->cmd_buf[3] << 8)  | d->cmd_buf[4];
            d->cmd_idx = 0;
            d->tx_len = 0; d->tx_pos = 0;

            if (d->is_acmd) {
                d->is_acmd = 0;
                if (cmd == 41) { sd_q(d, 0x00); d->state = 2; return 0xFF; }
            }
            switch (cmd) {
                case 0:  sd_q(d, 0x01); d->state = 2; break;
                case 8:  sd_q(d, 0x01); sd_q(d, 0x00); sd_q(d, 0x00);
                         sd_q(d, 0x01); sd_q(d, arg & 0xFF); d->state = 2; break;
                case 55: d->is_acmd = 1; sd_q(d, 0x01); d->state = 2; break;
                case 58: sd_q(d, 0x00); sd_q(d, 0xC0); sd_q(d, 0xFF);
                         sd_q(d, 0x80); sd_q(d, 0x00); d->state = 2; break;
                case 12:
                    d->multi = 0;
                    d->next_state = 0;
                    sd_q(d, 0x00);
                    d->state = 2;
                    break;
                case 17:
                    d->cur_lba = arg;
                    memset(d->sec_buf, 0, sizeof(d->sec_buf));
                    if (d->fp && fseek(d->fp, (long)d->cur_lba * 512L, SEEK_SET) == 0)
                        (void)fread(d->sec_buf, 1, 512, d->fp);
                    sd_q(d, 0x00); sd_q(d, 0xFE);
                    for (int i = 0; i < 512; i++) sd_q(d, d->sec_buf[i]);
                    sd_q(d, 0xFF); sd_q(d, 0xFF);
                    d->state = 2; break;
                case 18:
                    d->cur_lba = arg;
                    d->multi = 18;
                    memset(d->sec_buf, 0, sizeof(d->sec_buf));
                    if (d->fp && fseek(d->fp, (long)d->cur_lba * 512L, SEEK_SET) == 0)
                        (void)fread(d->sec_buf, 1, 512, d->fp);
                    sd_q(d, 0x00); sd_q(d, 0xFE);
                    for (int i = 0; i < 512; i++) sd_q(d, d->sec_buf[i]);
                    sd_q(d, 0xFF); sd_q(d, 0xFF);
                    d->state = 2;
                    break;
                case 25:
                    d->cur_lba = arg;
                    d->rx_pos = 0;
                    d->multi = 25;
                    sd_q(d, 0x00);
                    d->state = 2;
                    d->next_state = 3;
                    break;
                case 24:
                    d->cur_lba = arg; d->rx_pos = 0;
                    sd_q(d, 0x00); d->state = 2; d->next_state = 3; break;
                default: sd_q(d, 0x00); d->state = 2; break;
            }
        }
    }
    return 0xFF;
}

#endif