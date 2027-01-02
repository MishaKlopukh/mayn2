#include "mod_spi.h"

static inline int spi_cs0_n(const mod_spi_t *s) {
    return (int)((s->ctrl >> 3) & 1u);
}

static inline mayn_word_t spi_buf_get(const mod_spi_t *s, uint32_t word_idx) {
    mayn_word_t w = 0;
    uint32_t base = word_idx * SPI_BPW;
    for (uint32_t i = 0; i < SPI_BPW; i++) {
        w = (w << 8) | (mayn_word_t)s->sec_buf[base + i];
    }
    return w;
}

static inline void spi_buf_set(mod_spi_t *s, uint32_t word_idx, mayn_word_t w) {
    uint32_t base = word_idx * SPI_BPW;
    for (uint32_t i = 0; i < SPI_BPW; i++) {
        s->sec_buf[base + i] = (uint8_t)((w >> ((SPI_BPW - 1u - i) * 8u)) & 0xFFu);
    }
}

void mod_spi_init(mod_spi_t *s, spi_xfer_fn xfer, void *dev_ctx) {
    s->rx_byte = 0xFF;
    s->status  = 0;
    s->ctrl    = (((1u << SPI_N_CS) - 1u) << 3); /* all cs_n = 1, mode 0 */
    s->div     = 250;
    s->xfer    = xfer;
    s->dev_ctx = dev_ctx;
    for (int i = 0; i < 512; i++) s->sec_buf[i] = 0;
}

bus_status_t mod_spi_read(mod_spi_t *s, mayn_word_t offset, mayn_word_t *val) {
    if (offset >= SPI_OFF_BUF && offset < (SPI_OFF_BUF + SPI_BUF_WORDS)) {
        *val = spi_buf_get(s, (uint32_t)(offset - SPI_OFF_BUF));
        return BUS_OK;
    }
    switch (offset) {
        case SPI_OFF_STATUS: {
            uint32_t cs_all = (s->ctrl >> 3) & ((1u << SPI_N_CS) - 1u);
            uint32_t cs_active = (cs_all != ((1u << SPI_N_CS) - 1u)) ? 1u : 0u;
            *val = (mayn_word_t)((cs_active << 1) | (s->status & 1u));
            return BUS_OK;
        }
        case SPI_OFF_CTRL: *val = (mayn_word_t)s->ctrl;    return BUS_OK;
        case SPI_OFF_DIV:  *val = (mayn_word_t)s->div;     return BUS_OK;
        case SPI_OFF_TXRX: *val = (mayn_word_t)s->rx_byte; return BUS_OK;
        default:           *val = 0;                       return BUS_OK;
    }
}

bus_status_t mod_spi_write(mod_spi_t *s, mayn_word_t offset, mayn_word_t val) {
    if (offset >= SPI_OFF_BUF && offset < (SPI_OFF_BUF + SPI_BUF_WORDS)) {
        spi_buf_set(s, (uint32_t)(offset - SPI_OFF_BUF), val);
        return BUS_OK;
    }
    switch (offset) {
        case SPI_OFF_CTRL: {
            uint32_t mask = (((1u << SPI_N_CS) - 1u) << 3) | 0x06u;
            uint32_t next_ctrl = (uint32_t)val & mask;
            s->ctrl = next_ctrl;
            if (spi_cs0_n(s) && s->xfer)
                (void)s->xfer(s->dev_ctx, 0xFF, 1); /* notify CS deassert */
            return BUS_OK;
        }
        case SPI_OFF_DIV:
            s->div = (uint32_t)(val & 0xFFu);
            return BUS_OK;
        case SPI_OFF_TXRX: {
            int cs_n = spi_cs0_n(s);
            if (!cs_n && s->xfer)
                s->rx_byte = s->xfer(s->dev_ctx, (uint8_t)(val & 0xFFu), cs_n);
            else
                s->rx_byte = 0xFF;
            return BUS_OK;
        }
        case SPI_OFF_BURST: {
            uint32_t mode = (uint32_t)(val & 3u);
            int cs_n = spi_cs0_n(s);
            if (!cs_n && s->xfer) {
                if (mode == 1u) {
                    for (int i = 0; i < 512; i++)
                        (void)s->xfer(s->dev_ctx, s->sec_buf[i], cs_n);
                } else if (mode == 2u) {
                    for (int i = 0; i < 512; i++)
                        s->sec_buf[i] = s->xfer(s->dev_ctx, 0xFF, cs_n);
                }
            }
            return BUS_OK;
        }
        default:
            return BUS_OK;
    }
}