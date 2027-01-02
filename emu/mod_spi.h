#ifndef MAYN_MOD_SPI_H
#define MAYN_MOD_SPI_H

#include "mayn_types.h"
#include <stdint.h>

typedef uint8_t (*spi_xfer_fn)(void *ctx, uint8_t tx, int cs_n);

typedef struct {
    uint8_t     rx_byte;
    uint32_t    status;   /* bit 0: busy (always 0 in emu), bit 1: rx_ready */
    uint32_t    ctrl;     /* bit 0: cs_n (default 1 = deasserted) */
    uint32_t    div;
    spi_xfer_fn xfer;
    void       *dev_ctx;
} mod_spi_t;

void         mod_spi_init(mod_spi_t *s, spi_xfer_fn xfer, void *dev_ctx);
bus_status_t mod_spi_read(mod_spi_t *s, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_spi_write(mod_spi_t *s, mayn_word_t offset, mayn_word_t val);

#endif
