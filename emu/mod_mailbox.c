#include "mod_mailbox.h"

void mod_mailbox_init(mod_mailbox_t *mb) {
    mb->head = 0;
    mb->tail = 0;
    mb->count = 0;
}

bus_status_t mod_mailbox_read(mod_mailbox_t *mb, mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x01: /* RX: pop word, stall if empty */
            if (mb->count == 0) return BUS_STALL;
            *val = mb->buf[mb->head];
            mb->head = (mb->head + 1) % MAILBOX_DEPTH;
            mb->count--;
            return BUS_OK;
        case 0x02: { /* STATUS: [15:0] count, bit 16 empty, bit 17 full */
            mayn_word_t st = mb->count & 0xFFFF;
            if (mb->count == 0) st |= (1U << 16);
            if (mb->count == MAILBOX_DEPTH) st |= (1U << 17);
            *val = st;
            return BUS_OK;
        }
        default:
            *val = 0;
            return BUS_OK;
    }
}

bus_status_t mod_mailbox_write(mod_mailbox_t *mb, mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x00) { /* TX: push word, stall if full */
        if (mb->count == MAILBOX_DEPTH) return BUS_STALL;
        mb->buf[mb->tail] = val;
        mb->tail = (mb->tail + 1) % MAILBOX_DEPTH;
        mb->count++;
        return BUS_OK;
    }
    return BUS_OK;
}
