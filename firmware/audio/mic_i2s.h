#ifndef MIC_I2S_H
#define MIC_I2S_H

#include <stdint.h>

#define MIC_RING_LEN   8192u

void     mic_init(float gain);
void     mic_start(void);
uint32_t mic_written(void);

int      mic_read(uint32_t from, int16_t *dst, uint32_t n);

#endif
