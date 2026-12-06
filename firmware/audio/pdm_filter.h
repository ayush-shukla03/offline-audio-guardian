#ifndef PDM_FILTER_H
#define PDM_FILTER_H

#include <stdint.h>

void pdm_filter_init(float gain);

void pdm_filter_process(const uint16_t *pdm, uint32_t nwords, int16_t *pcm);

#endif
