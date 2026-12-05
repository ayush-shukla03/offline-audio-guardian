/* pdm_filter.h - 1-bit PDM (1.024 MHz) -> 16-bit PCM (16 kHz), decimation 64.
 * Input: 16-bit words exactly as the I2S peripheral delivers them (MSB = oldest
 * bit).  Every 4 input words produce 1 PCM sample.
 */
#ifndef PDM_FILTER_H
#define PDM_FILTER_H

#include <stdint.h>

void pdm_filter_init(float gain);          /* gain applied after decimation   */
/* nwords must be a multiple of 4; writes nwords/4 samples to pcm            */
void pdm_filter_process(const uint16_t *pdm, uint32_t nwords, int16_t *pcm);

#endif
