#include "mod_uart.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/select.h>
#include <termios.h>

static struct termios g_orig_termios;
static int g_tty_raw = 0;
static int g_tty_atexit = 0;

static void tty_restore(void) {
    if (g_tty_raw && isatty(STDIN_FILENO)) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_orig_termios);
        g_tty_raw = 0;
    }
}

static void tty_set_raw(int enable) {
    if (!isatty(STDIN_FILENO)) return;
    if (enable) {
        if (!g_tty_raw) {
            if (tcgetattr(STDIN_FILENO, &g_orig_termios) == 0) {
                if (!g_tty_atexit) {
                    atexit(tty_restore);
                    g_tty_atexit = 1;
                }
                struct termios raw = g_orig_termios;
                raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
                raw.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
                raw.c_cc[VMIN] = 1;
                raw.c_cc[VTIME] = 0;
                if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
                    g_tty_raw = 1;
                }
            }
        }
    } else {
        tty_restore();
    }
}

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
            /* bit0 = rx_ready, bit1 = host stdin is interactive TTY */
            *val = (stdin_has_data() ? 1 : 0) | (isatty(STDIN_FILENO) ? 2 : 0);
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
    } else if (offset == 0x03) {
        tty_set_raw(val != 0);
    }
    return BUS_OK;
}
