/* kws_features.h - MFCC front end, implements ml_handoff/FEATURE_SPEC.md
 *
 *   640-sample frame (40 ms), hop 320 (20 ms), periodic Hann, 1024-pt FFT,
 *   power spectrum, 40-band mel (exact weights from the CSV), ln(x + 1e-6),
 *   DCT-II keep 10, per-coefficient normalise, int8 quantise.
 */
#ifndef KWS_FEATURES_H
#define KWS_FEATURES_H

#include <stdint.h>

#define KWS_FRAME_LEN   640
#define KWS_HOP         320
#define KWS_NMFCC       10
#define KWS_NFRAMES     49
#define KWS_WINDOW      16000

/* one frame of 640 int16 samples -> 10 raw MFCCs */
void kws_mfcc_frame(const int16_t *x, float *mfcc);

/* 10 raw MFCCs -> 10 int8 model inputs (normalise + quantise) */
void kws_mfcc_quant(const float *mfcc, int8_t *q);

/* whole 1 s clip (16000 samples) -> [49][10] raw (may be NULL) and int8 */
void kws_features_clip(const int16_t *clip, float *mfcc_raw, int8_t *q);

#endif
