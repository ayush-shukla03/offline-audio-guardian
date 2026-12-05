/* mic_i2s.h - on-board MP45DT02 PDM microphone via I2S2 + DMA1 Stream 3
 *
 * PCM (16 kHz, int16) lands in a ring buffer.  Samples are addressed by an
 * absolute, ever-increasing index so the consumer can detect overruns.
 */
#ifndef MIC_I2S_H
#define MIC_I2S_H

#include <stdint.h>

#define MIC_RING_LEN   8192u                 /* 512 ms of audio, power of 2 */

void     mic_init(float gain);
void     mic_start(void);
uint32_t mic_written(void);                  /* total samples produced so far */
/* copy n samples starting at absolute index 'from'; returns 0 on overrun */
int      mic_read(uint32_t from, int16_t *dst, uint32_t n);

#endif
