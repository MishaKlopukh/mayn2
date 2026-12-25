#include "mod_uart.h"
#include <stdio.h>

bus_status_t mod_uart_read(mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x01: {
            int c = getchar();
            if (c == EOF) {
                *val = 0; /* EOF / EOT lets Forth exit cleanly on piped input */
                return BUS_OK;
            }
            *val = (mayn_word_t)(unsigned char)c;
            return BUS_OK;
        }
        case 0x02:
            *val = 1; /* rx_ready=1, tx_full=0 */
            return BUS_OK;
        default:
            *val = 0;
            return BUS_OK;
    }
}

bus_status_t mod_uart_write(mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x00) {
        putchar((int)(val & 0xFF));
        fflush(stdout);
    }
    return BUS_OK;
}
