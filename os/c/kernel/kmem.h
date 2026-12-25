#ifndef MAYNCOS_KMEM_H
#define MAYNCOS_KMEM_H

#include "mayn.h"

/* ============================================================================
 * Kernel Heap Allocator (First-Fit Coalescing, 2048-word arena)
 * Block header (2 words): [0] = word count, [1] = 0 (free) or 1 (used)
 * ============================================================================ */

#define KHEAP_WORDS 2048
int kheap[KHEAP_WORDS];

static void kmem_init(void) {
    kheap[0] = KHEAP_WORDS - 2;
    kheap[1] = 0;
}

static int *kmalloc(int words) {
    int off = 0;
    if (words <= 0) words = 1;
    while (off < KHEAP_WORDS) {
        int sz = kheap[off];
        int used = kheap[off + 1];
        if (!used && sz >= words) {
            if (sz >= words + 4) {
                kheap[off] = words;
                kheap[off + 1] = 1;
                kheap[off + 2 + words] = sz - words - 2;
                kheap[off + 3 + words] = 0;
            } else {
                kheap[off + 1] = 1;
            }
            return &kheap[off + 2];
        }
        off += sz + 2;
    }
    return (int *)0;
}

static void kfree(int *ptr) {
    int off = 0;
    if (!ptr) return;
    while (off < KHEAP_WORDS) {
        int sz = kheap[off];
        if (&kheap[off + 2] == ptr) {
            kheap[off + 1] = 0;
            break;
        }
        off += sz + 2;
    }
    /* Coalesce adjacent free blocks */
    off = 0;
    while (off < KHEAP_WORDS) {
        int sz = kheap[off];
        int next = off + sz + 2;
        if (!kheap[off + 1] && next < KHEAP_WORDS && !kheap[next + 1]) {
            kheap[off] = sz + 2 + kheap[next];
        } else {
            off = next;
        }
    }
}

static void kmem_report(void) {
    int off = 0, used_w = 0, free_w = 0, blocks = 0;
    while (off < KHEAP_WORDS) {
        int sz = kheap[off];
        if (kheap[off + 1]) used_w += sz;
        else free_w += sz;
        blocks++;
        off += sz + 2;
    }
    prints("Heap: used="); print_int(used_w);
    prints(" free="); print_int(free_w);
    prints(" blocks="); print_int(blocks); putc('\n');
}

#endif
