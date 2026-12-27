#ifndef MAYNCOS_FS_H
#define MAYNCOS_FS_H

#include "mayn.h"
#include "string.h"

/* ============================================================================
 * RAMFS + Persistent Block Disk Driver (Tile 0x400 via Window 3)
 * ============================================================================ */

#define FS_MAX_FILES 8
#define FS_NAME_MAX  16
#define FS_DATA_MAX  192

#define BLK_WIN      3
#define BLK_BASE     (4 * WIN_SIZE)
#define BLK_LBA      (BLK_BASE + 0)
#define BLK_CMD      (BLK_BASE + 1)
#define BLK_STATUS   (BLK_BASE + 2)
#define BLK_BUF      (BLK_BASE + 0x100)
#define DISK_MAGIC   0x4D434F53 /* "MCOS" */

typedef struct {
    int  used;
    int  is_bin;
    char name[FS_NAME_MAX];
    char data[FS_DATA_MAX];
    int  bin[FS_DATA_MAX];
    int  size;
} fs_file_t;

fs_file_t fs_files[FS_MAX_FILES];

static int fs_find(const char *name) {
    int i;
    for (i = 0; i < FS_MAX_FILES; i++) {
        if (fs_files[i].used && m_strcmp(fs_files[i].name, name) == 0) return i;
    }
    return -1;
}

static int fs_write(const char *name, const char *content) {
    int idx = fs_find(name);
    int i;
    if (idx < 0) {
        for (i = 0; i < FS_MAX_FILES; i++) {
            if (!fs_files[i].used) { idx = i; break; }
        }
    }
    if (idx < 0) return -1;
    fs_files[idx].used = 1;
    fs_files[idx].is_bin = 0;
    m_strncpy(fs_files[idx].name, name, FS_NAME_MAX);
    m_strncpy(fs_files[idx].data, content, FS_DATA_MAX);
    fs_files[idx].size = m_strlen(fs_files[idx].data);
    return idx;
}

static int fs_alloc_bin(const char *name) {
    int idx = fs_find(name);
    int i;
    if (idx < 0) {
        for (i = 0; i < FS_MAX_FILES; i++) {
            if (!fs_files[i].used) { idx = i; break; }
        }
    }
    if (idx < 0) return -1;
    fs_files[idx].used = 1;
    fs_files[idx].is_bin = 1;
    m_strncpy(fs_files[idx].name, name, FS_NAME_MAX);
    fs_files[idx].size = 0;
    return idx;
}

static int fs_delete(const char *name) {
    int idx = fs_find(name);
    if (idx < 0) return -1;
    fs_files[idx].used = 0;
    fs_files[idx].name[0] = 0;
    fs_files[idx].size = 0;
    return 0;
}

static int fs_count(void) {
    int i, n = 0;
    for (i = 0; i < FS_MAX_FILES; i++) if (fs_files[i].used) n++;
    return n;
}

static void fs_list(void) {
    int i;
    prints("NAME             TYPE  SIZE\n");
    for (i = 0; i < FS_MAX_FILES; i++) {
        if (fs_files[i].used) {
            int len = m_strlen(fs_files[i].name);
            int p;
            prints(fs_files[i].name);
            for (p = len; p < 17; p++) putc(' ');
            prints(fs_files[i].is_bin ? "BIN   " : "TXT   ");
            print_int(fs_files[i].size);
            putc('\n');
        }
    }
}

static int fs_disk_save(void) {
    int i, count = 0;
    mux_map(BLK_WIN, TILE_BLK, 0);
    for (i = 0; i < FS_MAX_FILES; i++) if (fs_files[i].used) count++;

    /* Sector 0: directory header */
    poke(BLK_BUF + 0, DISK_MAGIC);
    poke(BLK_BUF + 1, count);
    poke(BLK_LBA, 0);
    poke(BLK_CMD, 2);
    if (peek(BLK_STATUS) != 0) return -1;

    /* Sectors 1..count: packed files */
    int sec = 1;
    for (i = 0; i < FS_MAX_FILES; i++) {
        if (!fs_files[i].used) continue;
        int j;
        for (j = 0; j < FS_NAME_MAX; j++) poke(BLK_BUF + j, fs_files[i].name[j]);
        poke(BLK_BUF + 16, fs_files[i].size);
        poke(BLK_BUF + 17, fs_files[i].is_bin);
        for (j = 0; j < fs_files[i].size && j < FS_DATA_MAX; j++) {
            poke(BLK_BUF + 18 + j, fs_files[i].is_bin ? fs_files[i].bin[j] : fs_files[i].data[j]);
        }
        poke(BLK_BUF + 18 + fs_files[i].size, 0);
        poke(BLK_LBA, sec++);
        poke(BLK_CMD, 2);
    }
    return count;
}

static int fs_disk_load(void) {
    int i;
    mux_map(BLK_WIN, TILE_BLK, 0);
    poke(BLK_LBA, 0);
    poke(BLK_CMD, 1);
    if (peek(BLK_STATUS) != 0 || peek(BLK_BUF + 0) != DISK_MAGIC) return -1;

    int count = peek(BLK_BUF + 1);
    if (count < 0 || count > FS_MAX_FILES) return -1;
    for (i = 0; i < FS_MAX_FILES; i++) fs_files[i].used = 0;

    for (i = 0; i < count; i++) {
        int j;
        poke(BLK_LBA, i + 1);
        poke(BLK_CMD, 1);
        fs_files[i].used = 1;
        for (j = 0; j < FS_NAME_MAX; j++) fs_files[i].name[j] = peek(BLK_BUF + j);
        fs_files[i].name[FS_NAME_MAX - 1] = 0;
        int sz = peek(BLK_BUF + 16);
        int isb = peek(BLK_BUF + 17);
        if (sz < 0) sz = 0;
        if (sz >= FS_DATA_MAX) sz = FS_DATA_MAX - 1;
        fs_files[i].size = sz;
        fs_files[i].is_bin = isb ? 1 : 0;
        for (j = 0; j < sz; j++) {
            int v = peek(BLK_BUF + 18 + j);
            if (isb) fs_files[i].bin[j] = v;
            else fs_files[i].data[j] = v;
        }
        if (!isb) fs_files[i].data[sz] = 0;
    }
    return count;
}

static void fs_init_defaults(void) {
    int i;
    for (i = 0; i < FS_MAX_FILES; i++) fs_files[i].used = 0;
    fs_write("welcome.txt", "MAYN-C-OS v0.3\n");
    fs_write("sum.c", "int main() { int s = 0; int i = 1; while (i <= 10) { s = s + i; i = i + 1; } return s; }\n");
    fs_write("fib.c", "int main() { int a = 0; int b = 1; int i = 0; while (i < 10) { int t = a + b; a = b; b = t; i = i + 1; } return a; }\n");
}

#endif
