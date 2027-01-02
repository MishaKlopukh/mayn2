#ifndef MAYN_MOD_SPI_H
#define MAYN_MOD_SPI_H

#include "mayn_types.h"
#include <stdint.h>

#define SPI_OFF_STATUS  0x00u
#define SPI_OFF_CTRL    0x01u   /* bits[2:1]={CPOL,CPHA}, bits[N_CS+2:3]=cs_n (active-low) */
#define SPI_OFF_DIV     0x02u
#define SPI_OFF_TXRX    0x03u
#define SPI_OFF_BURST   0x04u   /* 1=TX 512B from sec_buf, 2=RX 512B into sec_buf */
#define SPI_OFF_BUF     0x0100u

#define SPI_N_CS        4u
#define SPI_BPW         ((uint32_t)sizeof(mayn_word_t))
#define SPI_BUF_WORDS   (512u / SPI_BPW)

typedef uint8_t (*spi_xfer_fn)(void *ctx, uint8_t tx, int cs_n);

typedef struct {
    uint8_t     rx_byte;
    uint32_t    status;       /* bit 0: busy (0 in emu), bit 1: cs_active */
    uint32_t    ctrl;         /* bits[2:1]: mode, bits[6:3]: cs_n (default all 1s) */
    uint32_t    div;
    uint8_t     sec_buf[512]; /* packed MSB-first into mayn_word_t */
    spi_xfer_fn xfer;
    void       *dev_ctx;
} mod_spi_t;

void         mod_spi_init(mod_spi_t *s, spi_xfer_fn xfer, void *dev_ctx);
bus_status_t mod_spi_read(mod_spi_t *s, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_spi_write(mod_spi_t *s, mayn_word_t offset, mayn_word_t val);

#endif