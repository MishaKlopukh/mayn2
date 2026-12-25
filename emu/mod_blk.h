#ifndef MOD_BLK_H
#define MOD_BLK_H

#include "mayn_types.h"
#include <stdio.h>

#define BLK_WORDS 256

typedef struct {
    FILE       *fp;
    mayn_word_t lba;
    mayn_word_t status;
    mayn_word_t count;
    mayn_word_t buf[BLK_WORDS];
} mod_blk_t;

void mod_blk_init(mod_blk_t *b, const char *path);
void mod_blk_close(mod_blk_t *b);
bus_status_t mod_blk_read(mod_blk_t *b, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_blk_write(mod_blk_t *b, mayn_word_t offset, mayn_word_t val);

#endif
