#ifndef MOD_UART_H
#define MOD_UART_H

#include "mayn_types.h"

bus_status_t mod_uart_read(mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_uart_write(mayn_word_t offset, mayn_word_t val);

#endif
