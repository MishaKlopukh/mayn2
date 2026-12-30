#include "mod_input.h"
#include <string.h>

void mod_input_init(mod_input_t *in) {
    memset(in, 0, sizeof(*in));
}

void mod_input_push(mod_input_t *in, uint32_t ev) {
    uint32_t type = (ev >> 24) & 0xFF;
    if (type == EV_MOUSE_MOVE || type == EV_MOUSE_DOWN || type == EV_MOUSE_UP) {
        in->mouse_x = ev & 0xFF;
        in->mouse_y = (ev >> 8) & 0xFF;
        uint32_t btn = (ev >> 16) & 0xFF;
        if (type == EV_MOUSE_DOWN && btn > 0 && btn <= 8) in->mouse_btn |= (1u << (btn - 1));
        if (type == EV_MOUSE_UP   && btn > 0 && btn <= 8) in->mouse_btn &= ~(1u << (btn - 1));
    }
    if (type == EV_MOUSE_MOVE && in->count > 0) {
        int last = (in->tail + INPUT_FIFO_CAP - 1) % INPUT_FIFO_CAP;
        if (((in->fifo[last] >> 24) & 0xFF) == EV_MOUSE_MOVE) {
            in->fifo[last] = ev;
            return;
        }
    }
    if (in->count >= INPUT_FIFO_CAP) return;
    in->fifo[in->tail] = ev;
    in->tail = (in->tail + 1) % INPUT_FIFO_CAP;
    in->count++;
}

bus_status_t mod_input_read(mod_input_t *in, mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x00: *val = in->count; return BUS_OK;
        case 0x01:
            if (in->count == 0) { *val = 0; return BUS_OK; }
            *val = in->fifo[in->head];
            in->head = (in->head + 1) % INPUT_FIFO_CAP;
            in->count--;
            return BUS_OK;
        case 0x02:
            if (in->count == 0) return BUS_STALL;
            *val = in->fifo[in->head];
            in->head = (in->head + 1) % INPUT_FIFO_CAP;
            in->count--;
            return BUS_OK;
        case 0x03: *val = in->mouse_x; return BUS_OK;
        case 0x04: *val = in->mouse_y; return BUS_OK;
        case 0x05: *val = in->mouse_btn; return BUS_OK;
        default:   *val = 0; return BUS_OK;
    }
}

bus_status_t mod_input_write(mod_input_t *in, mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x06) {
        mod_input_push(in, (uint32_t)val);
        return BUS_OK;
    }
    return BUS_OK;
}
