/* kws_net.c - see kws_net.h */
#include <math.h>
#include <stdint.h>

/* round half to even (same as numpy / lrintf) without needing lrintf */
static int32_t round_even(float x)
{
    volatile float r = x + 12582912.0f;        /* 1.5 * 2^23 */
    return (int32_t)(r - 12582912.0f);
}
#include "kws_net.h"
#include "kws_weights.h"

const char *const kws_labels[KWS_CLASSES] = {
    "_silence_", "_unknown_", "yes", "no", "up", "down",
    "left", "right", "on", "off", "stop", "go"
};

#define OH   25            /* activation map after conv0: 25 x 5 x 64 */
#define OW   5
#define CH   64
#define ACT_SIZE (OH * OW * CH)

static int8_t buf_a[ACT_SIZE];
static int8_t buf_b[ACT_SIZE];

/* ------------------------- TFLite fixed-point helpers ---------------------- */
static int32_t sat_rdh_mul(int32_t a, int32_t b)          /* SaturatingRoundingDoublingHighMul */
{
    int64_t ab;
    int32_t nudge;
    if (a == b && a == INT32_MIN) return INT32_MAX;
    ab = (int64_t)a * (int64_t)b;
    nudge = ab >= 0 ? (1 << 30) : (1 - (1 << 30));
    return (int32_t)((ab + nudge) / (1LL << 31));
}

static int32_t rdiv_pot(int32_t x, int exponent)          /* RoundingDivideByPOT */
{
    int32_t mask, remainder, threshold;
    if (exponent == 0) return x;
    mask = (int32_t)((1LL << exponent) - 1);
    remainder = x & mask;
    threshold = (mask >> 1) + ((x < 0) ? 1 : 0);
    return (x >> exponent) + ((remainder > threshold) ? 1 : 0);
}

/* MultiplyByQuantizedMultiplier, two flavours:
   mbqm()        - classic double rounding (TFLite conv / depthwise / mean)
   mbqm_single() - single 64-bit rounding step.  The TFLite build used to check
                   this code (ai-edge-litert, REFERENCE kernels) requantises the
                   FULLY_CONNECTED output this way; using it there makes the C
                   logits match TFLite bit for bit (tools/host_test.py).       */
static int32_t mbqm_single(int32_t x, int32_t mult, int shift)
{
    int total = 31 - shift;
    return (int32_t)(((int64_t)x * mult + (1LL << (total - 1))) >> total);
}

static int32_t mbqm(int32_t x, int32_t mult, int shift)
{
    int left  = shift > 0 ? shift : 0;
    int right = shift > 0 ? 0 : -shift;
    return rdiv_pot(sat_rdh_mul(x * (1 << left), mult), right);
}

static int8_t requant(int32_t acc, int32_t mult, int shift, int32_t zp, int32_t lo, int32_t hi)
{
    acc = mbqm(acc, mult, shift) + zp;
    if (acc < lo) acc = lo;
    if (acc > hi) acc = hi;
    return (int8_t)acc;
}

/* ---------------- conv0: [49][10][1] -> [25][5][64], 10x4, stride 2, SAME --- */
static void conv0(const int8_t *in, int8_t *out)
{
    const int IH = 49, IW = 10, KH = 10, KW = 4, PT = 4, PL = 1;  /* SAME pads */
    int oy, ox, oc, ky, kx;
    for (oy = 0; oy < OH; oy++) {
        for (ox = 0; ox < OW; ox++) {
            for (oc = 0; oc < CH; oc++) {
                const int8_t *w = &k_conv0_w[oc * KH * KW];
                int32_t acc = k_conv0_b[oc];
                for (ky = 0; ky < KH; ky++) {
                    int iy = oy * 2 - PT + ky;
                    if (iy < 0 || iy >= IH) continue;
                    for (kx = 0; kx < KW; kx++) {
                        int ix = ox * 2 - PL + kx;
                        if (ix < 0 || ix >= IW) continue;
                        acc += ((int32_t)in[iy * IW + ix] - K_CONV0_IN_ZP) * w[ky * KW + kx];
                    }
                }
                out[(oy * OW + ox) * CH + oc] =
                    requant(acc, k_conv0_mult[oc], k_conv0_shift[oc],
                            K_CONV0_OUT_ZP, K_CONV0_ACT_MIN, K_CONV0_ACT_MAX);
            }
        }
    }
}

/* ---------------- depthwise 3x3, stride 1, SAME (pad 1) -------------------- */
static void dwconv(const int8_t *in, int8_t *out, const int8_t *w, const int32_t *b,
                   const int32_t *mult, const int8_t *shift,
                   int32_t in_zp, int32_t out_zp, int32_t lo, int32_t hi)
{
    int oy, ox, c, ky, kx;
    for (oy = 0; oy < OH; oy++) {
        for (ox = 0; ox < OW; ox++) {
            for (c = 0; c < CH; c++) {
                int32_t acc = b[c];
                for (ky = 0; ky < 3; ky++) {
                    int iy = oy - 1 + ky;
                    if (iy < 0 || iy >= OH) continue;
                    for (kx = 0; kx < 3; kx++) {
                        int ix = ox - 1 + kx;
                        if (ix < 0 || ix >= OW) continue;
                        acc += ((int32_t)in[(iy * OW + ix) * CH + c] - in_zp) * w[(ky * 3 + kx) * CH + c];
                    }
                }
                out[(oy * OW + ox) * CH + c] = requant(acc, mult[c], shift[c], out_zp, lo, hi);
            }
        }
    }
}

/* ---------------- pointwise 1x1 (64 -> 64) --------------------------------- */
static void pwconv(const int8_t *in, int8_t *out, const int8_t *w, const int32_t *b,
                   const int32_t *mult, const int8_t *shift,
                   int32_t in_zp, int32_t out_zp, int32_t lo, int32_t hi)
{
    int p, oc, ic;
    for (p = 0; p < OH * OW; p++) {
        const int8_t *x = &in[p * CH];
        for (oc = 0; oc < CH; oc++) {
            const int8_t *wr = &w[oc * CH];
            int32_t acc = b[oc];
            for (ic = 0; ic < CH; ic++)
                acc += ((int32_t)x[ic] - in_zp) * wr[ic];
            out[p * CH + oc] = requant(acc, mult[oc], shift[oc], out_zp, lo, hi);
        }
    }
}

/* ---------------- global average pool (TFLite int8 MEAN over H,W) ----------
   Same as reference_ops::QuantizedMeanOrSum: the 1/n factor is folded into the
   multiplier as (mult << s) / n with s = floor(log2 n), shift becomes shift - s. */
static void mean_hw(const int8_t *in, int8_t *out)
{
    const int32_t n = OH * OW;                       /* 125 -> s = 6 */
    int s = 0, c, p;
    int32_t mult;
    while ((2 << s) <= n) s++;
    if (s > 31 + K_MEAN_SHIFT) s = 31 + K_MEAN_SHIFT;
    mult = (int32_t)(((int64_t)K_MEAN_MULT << s) / n);
    for (c = 0; c < CH; c++) {
        int32_t acc = 0;
        for (p = 0; p < n; p++) acc += (int32_t)in[p * CH + c] - K_MEAN_IN_ZP;
        acc = mbqm(acc, mult, K_MEAN_SHIFT - s);
        acc += K_MEAN_OUT_ZP;
        if (acc < -128) acc = -128;
        if (acc > 127)  acc = 127;
        out[c] = (int8_t)acc;
    }
}

/* ---------------- fully connected 64 -> 12 --------------------------------- */
static void fc(const int8_t *in, int8_t *out)
{
    int o, i;
    for (o = 0; o < KWS_CLASSES; o++) {
        int32_t acc = k_fc10_b[o];
        for (i = 0; i < CH; i++)
            acc += ((int32_t)in[i] - K_FC10_IN_ZP) * k_fc10_w[o * CH + i];
        acc = mbqm_single(acc, k_fc10_mult[o], k_fc10_shift[o]) + K_FC10_OUT_ZP;
        if (acc < K_FC10_ACT_MIN) acc = K_FC10_ACT_MIN;
        if (acc > K_FC10_ACT_MAX) acc = K_FC10_ACT_MAX;
        out[o] = (int8_t)acc;
    }
}

#define DW(n, i, o)  dwconv(i, o, k_dw##n##_w, k_dw##n##_b, k_dw##n##_mult, k_dw##n##_shift, \
                            K_DW##n##_IN_ZP, K_DW##n##_OUT_ZP, K_DW##n##_ACT_MIN, K_DW##n##_ACT_MAX)
#define PW(n, i, o)  pwconv(i, o, k_conv##n##_w, k_conv##n##_b, k_conv##n##_mult, k_conv##n##_shift, \
                            K_CONV##n##_IN_ZP, K_CONV##n##_OUT_ZP, K_CONV##n##_ACT_MIN, K_CONV##n##_ACT_MAX)

void kws_net_run(const int8_t *in, int8_t *logits)
{
    static int8_t pooled[CH];
    conv0(in, buf_a);
    DW(1, buf_a, buf_b);  PW(2, buf_b, buf_a);
    DW(3, buf_a, buf_b);  PW(4, buf_b, buf_a);
    DW(5, buf_a, buf_b);  PW(6, buf_b, buf_a);
    DW(7, buf_a, buf_b);  PW(8, buf_b, buf_a);
    mean_hw(buf_a, pooled);
    fc(pooled, logits);
}

void kws_softmax(const int8_t *logits, float *prob, int8_t *q)
{
    float mx = -1e30f, sum = 0.0f;
    float z[KWS_CLASSES];
    int i;
    for (i = 0; i < KWS_CLASSES; i++) {
        z[i] = ((int32_t)logits[i] - K_LOGIT_ZP) * K_LOGIT_SCALE;
        if (z[i] > mx) mx = z[i];
    }
    for (i = 0; i < KWS_CLASSES; i++) { z[i] = expf(z[i] - mx); sum += z[i]; }
    for (i = 0; i < KWS_CLASSES; i++) {
        prob[i] = z[i] / sum;
        if (q) {
            int32_t v = round_even(prob[i] / K_PROB_SCALE) + K_PROB_ZP;
            q[i] = (int8_t)(v < -128 ? -128 : (v > 127 ? 127 : v));
        }
    }
}
