#include <stdio.h>
#include "selftest.h"
#include "blob_map.h"
#include "blobs.h"
#include "kws_features.h"
#include "kws_net.h"
#include "app_ui.h"
#include "clock.h"

static int check_out(const int8_t *out, const int8_t *want, int *maxdiff)
{
    int k, best = 0, d;
    *maxdiff = 0;
    for (k = 0; k < KWS_CLASSES; k++) {
        d = out[k] - want[k];
        if (d < 0) d = -d;
        if (d > *maxdiff) *maxdiff = d;
        if (out[k] > out[best]) best = k;
    }
    return best;
}

int selftest_run(void)
{
    static int8_t q[KWS_NFRAMES * KWS_NMFCC];
    char line[54];
    int i, k, pass = 0, all_ok;
    uint32_t t0, net_us = 0;

    ui_page("SELF-TEST");
    ui_line(3, "A: network on golden int8 inputs", 1);
    for (i = 0; i < GOLDEN_COUNT; i++) {
        int8_t logits[KWS_CLASSES], out[KWS_CLASSES];
        float prob[KWS_CLASSES];
        int best, maxdiff, ok;

        t0 = cycles_now();
        // part A: net only, golden int8 inputs
        kws_net_run(golden_in[i], logits);
        kws_softmax(logits, prob, out);
        net_us = cycles_to_us(cycles_now() - t0);

        best = check_out(out, golden_out[i], &maxdiff);
        ok = (best == golden_label[i]) && maxdiff <= 1;
        pass += ok;
        snprintf(line, sizeof line, "clip%d %-6s -> %-6s %3d%%  d=%d  %s", i,
                 kws_labels[golden_label[i]], kws_labels[best],
                 (int)(prob[best] * 100.0f + 0.5f), maxdiff, ok ? "PASS" : "FAIL");
        ui_line(4 + i, line, ok);
    }
    snprintf(line, sizeof line, "%d/%d passed, net %lu ms", pass, GOLDEN_COUNT,
             (unsigned long)(net_us / 1000));
    ui_line(13, line, pass == GOLDEN_COUNT);
    all_ok = (pass == GOLDEN_COUNT);

    ui_line(16, "B: MFCC + network on golden WAV (data3_clip)", 1);
    if (!blob_ok(3)) {
        ui_line(17, "data3_clip not flashed - skipped", 1);
    } else {
        int8_t logits[KWS_CLASSES], out[KWS_CLASSES];
        float prob[KWS_CLASSES];
        int ndiff = 0, maxin = 0, best, maxdiff, ok;
        uint32_t feat_us;

        t0 = cycles_now();
        // part B: full mfcc + net on the stored clip
        kws_features_clip(golden_clip_pcm, 0, q);
        feat_us = cycles_to_us(cycles_now() - t0);
        for (k = 0; k < KWS_NFRAMES * KWS_NMFCC; k++) {
            int d = q[k] - golden_in[GOLDEN_CLIP_INDEX][k];
            if (d < 0) d = -d;
            if (d) ndiff++;
            if (d > maxin) maxin = d;
        }
        kws_net_run(q, logits);
        kws_softmax(logits, prob, out);
        best = check_out(out, golden_out[GOLDEN_CLIP_INDEX], &maxdiff);
        ok = maxin <= 1 && ndiff <= 5 && best == golden_label[GOLDEN_CLIP_INDEX];
        all_ok &= ok;
        snprintf(line, sizeof line, "input: %d/490 differ (max %d)  MFCC 1 s: %lu ms",
                 ndiff, maxin, (unsigned long)(feat_us / 1000));
        ui_line(17, line, ok);
        snprintf(line, sizeof line, "%s -> %s %d%%  %s", kws_labels[golden_label[GOLDEN_CLIP_INDEX]],
                 kws_labels[best], (int)(prob[best] * 100.0f + 0.5f), ok ? "PASS" : "FAIL");
        ui_line(18, line, ok);
    }
    ui_line(29, "press USER to go back to listening", 1);
    return all_ok;
}
