#include "mod_sram.h"
#include <assert.h>

int main(void) {
    mod_sram_t s;
    mayn_word_t value;
    assert(mod_sram_init(&s, 131072) == 0);
    assert(mod_sram_read(&s, 0xFFFF, &value) == BUS_OK && value == 0);
    assert(mod_sram_read(&s, 0xFFFF, &value) == BUS_OK && value == 1);
    assert(mod_sram_write(&s, 0xFFFF, 0) == BUS_OK);
    assert(mod_sram_read(&s, s.cells, &value) == BUS_OK && value == 0);
    assert(mod_sram_write(&s, s.cells, 0) == BUS_OK);
    assert(mod_sram_write(&s, 0x10000, 42) == BUS_OK);
    assert(mod_sram_read(&s, 0x10000, &value) == BUS_OK && value == 42);
    mod_sram_free(&s);
    return 0;
}
