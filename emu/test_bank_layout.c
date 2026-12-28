#include <assert.h>
#include <stdio.h>
#include "../maynix/kernel/bank_layout.h"

static void check(int words, int arch_bank_words) {
    int size = words < 0x140000 ? 4096 : arch_bank_words;
    int prev_end = 0;
    int n = 0;
    for (int i = 0; i < 56; i++) {
        int off = bank_layout_offset(words, arch_bank_words, i);
        if (off < 0) break;
        assert(off >= prev_end && off + size <= words);
        if (words < 0x40000) {
            assert(off >= 0x8000 && off + size <= 0xF000);
        } else if (words < 0x140000) {
            assert(off >= 0x14000 && off + size <= words - 0x8000);
        } else if (words < 0x1000000) {
            assert(off >= 0x100000 && off + size <= words - 0x20000);
        } else {
            assert(off >= 0xE20000);
        }
        prev_end = off + size;
        n++;
    }
    assert(words < 0xF000 ? n == 0 : n > 0);
}

int main(void) {
    const int sizes[] = {0xEFFF, 0xF000, 0xFFFF, 0x40000, 0x80000,
                         0x140000, 0x200000, 0x800000, 0x1000000};
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        check(sizes[i], 0x4000);
        check(sizes[i], 0x10000);
    }
    puts("bank layout boundaries: OK");
    return 0;
}
