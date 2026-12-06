#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

void     clock_init_168mhz(void);
void     cycles_init(void);
uint32_t cycles_now(void);
uint32_t cycles_to_us(uint32_t cyc);

#endif
