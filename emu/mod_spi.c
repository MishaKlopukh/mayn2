#include "mod_spi.h"

void mod_spi_init(mod_spi_t *s, spi_xfer_fn xfer, void *dev_ctx) {
    s->rx_byte = 0xFF;
    s->status  = 0;
    s->ctrl    = 1; /* cs_n = 1 (deasserted) */
    s->div     = 0;
    s->xfer    = xfer;
    s->dev_ctx = dev_ctx;
}

bus_status_t mod_spi_read(mod_spi_t *s, mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x00:
            *val = (mayn_word_t)s->rx_byte;
            s->status &= ~2u; /* clear RX_READY */
            return BUS_OK;
        case 0x01: *val = (mayn_word_t)s->status; return BUS_OK;
        case 0x02: *val = (mayn_word_t)s->ctrl;   return BUS_OK;
        case 0x03: *val = (mayn_word_t)s->div;    return BUS_OK;
        default:   *val = 0;                      return BUS_OK;
    }
}

bus_status_t mod_spi_write(mod_spi_t *s, mayn_word_t offset, mayn_word_t val) {
    switch (offset) {
        case 0x00: {
            int cs_n = (int)(s->ctrl & 1u);
            if (!cs_n && s->xfer)
                s->rx_byte = s->xfer(s->dev_ctx, (uint8_t)(val & 0xFFu), cs_n);
            else
                s->rx_byte = 0xFF;
            s->status |= 2u; /* RX_READY */
            return BUS_OK;
        }
        case 0x02: {
            uint32_t next_ctrl = (uint32_t)val & 7u;
            if ((next_ctrl & 1u) && s->xfer)
                (void)s->xfer(s->dev_ctx, 0xFF, 1); /* notify CS deassert */
            s->ctrl = next_ctrl;
            return BUS_OK;
        }
        case 0x03:
            s->div = (uint32_t)val;
            return BUS_OK;
        default:
            return BUS_OK;
    }
}
