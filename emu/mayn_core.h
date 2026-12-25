#ifndef MAYN_CORE_H
#define MAYN_CORE_H

#include "mayn_types.h"

typedef struct {
    uint32_t    id;
    mayn_word_t regs[7]; /* 0:IP, 1:RP, 2:SP, 3:FP, 4:RA, 5:RB, 6:RC */
    mayn_bus_t  bus;
    int         halted;
    int         trace;
} mayn_core_t;

void mayn_core_init(mayn_core_t *core, uint32_t id, mayn_bus_t bus, int trace);
int  mayn_core_step(mayn_core_t *core); /* returns 1 if stepped/stalled, 0 if halted */
void mayn_core_dump(const mayn_core_t *core);

#endif
