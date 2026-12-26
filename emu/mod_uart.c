#include "mod_uart.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/select.h>

static int stdin_has_data(void) {
    if (feof(stdin)) return 1;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(STDIN_FILENO, &rfds);
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    return select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0;
}

bus_status_t mod_uart_read(mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x01: {
            int c = getchar();
            if (c == EOF) {
                *val = 0; /* EOF / EOT lets OS exit cleanly on piped input */
                return BUS_OK;
            }
            *val = (mayn_word_t)(unsigned char)c;
            return BUS_OK;
        }
        case 0x02:
            *val = stdin_has_data() ? 1 : 0; /* bit0 = rx_ready */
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
