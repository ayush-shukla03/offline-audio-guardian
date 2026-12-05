/* clock.h - 168 MHz from HSI, plus DWT cycle counter for timing */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

void     clock_init_168mhz(void);   /* HSI 16 MHz -> PLL 168 MHz, APB1 42, APB2 84 */
void     cycles_init(void);
uint32_t cycles_now(void);
uint32_t cycles_to_us(uint32_t cyc);

#endif
