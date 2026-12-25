#ifndef MAYN_MOD_INPUT_H
#define MAYN_MOD_INPUT_H

#include "mayn_types.h"

#define INPUT_FIFO_CAP 256

#define EV_NONE       0
#define EV_KEY_DOWN   1
#define EV_KEY_UP     2
#define EV_MOUSE_DOWN 3
#define EV_MOUSE_UP   4
#define EV_MOUSE_MOVE 5
#define EV_QUIT       6

/*
 * Input Device Module (Tile 0x900)
 * Register map:
 *   0x00: IN_COUNT     (R)   - Number of queued events in FIFO
 *   0x01: IN_POP       (R)   - Non-blocking pop (returns 0 if empty)
 *   0x02: IN_WAIT      (R)   - Blocking pop (BUS_STALL if empty)
 *   0x03: IN_MOUSE_X   (R)   - Live mouse X (0..255)
 *   0x04: IN_MOUSE_Y   (R)   - Live mouse Y (0..191)
 *   0x05: IN_MOUSE_BTN (R)   - Live mouse button bitmask (bit0=L, bit1=R)
 *   0x06: IN_INJECT    (W)   - Inject packed 32-bit event into FIFO
 */
typedef struct {
    uint32_t fifo[INPUT_FIFO_CAP];
    uint32_t head;
    uint32_t tail;
    uint32_t count;
    uint32_t mouse_x;
    uint32_t mouse_y;
    uint32_t mouse_btn;
} mod_input_t;

void         mod_input_init(mod_input_t *in);
void         mod_input_push(mod_input_t *in, uint32_t ev);
bus_status_t mod_input_read(mod_input_t *in, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_input_write(mod_input_t *in, mayn_word_t offset, mayn_word_t val);

#endif /* MAYN_MOD_INPUT_H */
