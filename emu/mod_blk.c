#include "mod_blk.h"
#include <string.h>

void mod_blk_init(mod_blk_t *b, const char *path) {
    memset(b, 0, sizeof(*b));
    if (!path) {
        b->status = 1;
        return;
    }
    b->fp = fopen(path, "r+b");
    if (!b->fp) {
        b->fp = fopen(path, "w+b");
    }
    if (!b->fp) {
        perror(path);
        b->status = 1;
        return;
    }
    fseek(b->fp, 0, SEEK_END);
    long sz = ftell(b->fp);
    b->count = (mayn_word_t)(sz / (long)(BLK_WORDS * sizeof(mayn_word_t)));
    b->status = 0;
}

void mod_blk_close(mod_blk_t *b) {
    if (b->fp) {
        fclose(b->fp);
        b->fp = NULL;
    }
}

bus_status_t mod_blk_read(mod_blk_t *b, mayn_word_t offset, mayn_word_t *val) {
    if (offset == 0x00) { *val = b->lba; return BUS_OK; }
    if (offset == 0x02) { *val = b->status; return BUS_OK; }
    if (offset == 0x03) { *val = b->count; return BUS_OK; }
    if (offset >= 0x100 && offset < 0x100 + BLK_WORDS) {
        *val = b->buf[offset - 0x100];
        return BUS_OK;
    }
    *val = 0;
    return BUS_OK;
}

bus_status_t mod_blk_write(mod_blk_t *b, mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x00) {
        b->lba = val;
        return BUS_OK;
    }
    if (offset == 0x01) {
        if (!b->fp) { b->status = 1; return BUS_OK; }
        long byte_off = (long)b->lba * (long)(BLK_WORDS * sizeof(mayn_word_t));
        if (val == 1) { /* READ block */
            memset(b->buf, 0, sizeof(b->buf));
            if (fseek(b->fp, byte_off, SEEK_SET) == 0) {
                size_t n = fread(b->buf, sizeof(mayn_word_t), BLK_WORDS, b->fp);
                for (size_t i = 0; i < n; i++) b->buf[i] = mayn_bswap(b->buf[i]);
            }
            b->status = 0;
        } else if (val == 2) { /* WRITE block */
            mayn_word_t tmp[BLK_WORDS];
            for (int i = 0; i < BLK_WORDS; i++) tmp[i] = mayn_bswap(b->buf[i]);
            if (fseek(b->fp, byte_off, SEEK_SET) == 0 &&
                fwrite(tmp, sizeof(mayn_word_t), BLK_WORDS, b->fp) == BLK_WORDS) {
                fflush(b->fp);
                if (b->lba + 1 > b->count) b->count = b->lba + 1;
                b->status = 0;
            } else {
                b->status = 1;
            }
        }
        return BUS_OK;
    }
    if (offset >= 0x100 && offset < 0x100 + BLK_WORDS) {
        b->buf[offset - 0x100] = val;
        return BUS_OK;
    }
    return BUS_OK;
}
