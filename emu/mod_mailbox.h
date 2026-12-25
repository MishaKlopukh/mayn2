#ifndef MOD_MAILBOX_H
#define MOD_MAILBOX_H

#include "mayn_types.h"

#define MAILBOX_DEPTH 64

typedef struct {
    mayn_word_t buf[MAILBOX_DEPTH];
    uint32_t    head;
    uint32_t    tail;
    uint32_t    count;
} mod_mailbox_t;

void mod_mailbox_init(mod_mailbox_t *mb);
bus_status_t mod_mailbox_read(mod_mailbox_t *mb, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_mailbox_write(mod_mailbox_t *mb, mayn_word_t offset, mayn_word_t val);

#endif
