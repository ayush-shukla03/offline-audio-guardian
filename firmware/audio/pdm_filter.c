#include "pdm_filter.h"
#include "pdm_tables.h"

static uint8_t  hist[8];
static float    s1[PDM_FIR2_TAPS];
static uint32_t s1_pos;
static uint32_t phase;
static float    g_gain, dc_x1, dc_y1;

void pdm_filter_init(float gain)
{
    uint32_t i;
    for (i = 0; i < 8; i++) hist[i] = 0x55;   // 0x55 = half ones = silence
    for (i = 0; i < PDM_FIR2_TAPS; i++) s1[i] = 0.0f;
    s1_pos = 0; phase = 0;
    g_gain = gain * 32767.0f / (float)PDM_STAGE1_GAIN;
    dc_x1 = dc_y1 = 0.0f;
}

void pdm_filter_process(const uint16_t *pdm, uint32_t nwords, int16_t *pcm)
{
    uint32_t w, k;
    for (w = 0; w < nwords; w++) {
        int32_t acc;

        for (k = 0; k < 6; k++) hist[k] = hist[k + 2];
        hist[6] = (uint8_t)(pdm[w] >> 8);
        hist[7] = (uint8_t)(pdm[w] & 0xFF);

        // stage 1: sinc^4 decimate by 16, one table lookup per byte of the 64 bit window
        acc = pdm_lut[0][hist[0]] + pdm_lut[1][hist[1]] + pdm_lut[2][hist[2]] + pdm_lut[3][hist[3]]
            + pdm_lut[4][hist[4]] + pdm_lut[5][hist[5]] + pdm_lut[6][hist[6]] + pdm_lut[7][hist[7]];
        s1[s1_pos] = (float)acc;
        s1_pos = (s1_pos + 1) & (PDM_FIR2_TAPS - 1);

        // stage 2: 64 tap FIR, decimate by 4 -> 16kHz
        if (++phase == 4) {
            float y = 0.0f, out;
            uint32_t idx = s1_pos;
            int32_t v;
            phase = 0;
            for (k = 0; k < PDM_FIR2_TAPS; k++) {
                y += s1[idx] * pdm_fir2[k];
                idx = (idx + 1) & (PDM_FIR2_TAPS - 1);
            }
            y *= g_gain;
            out = y - dc_x1 + 0.995f * dc_y1;   // dc blocker
            dc_x1 = y; dc_y1 = out;
            v = (int32_t)out;
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            *pcm++ = (int16_t)v;
        }
    }
}
