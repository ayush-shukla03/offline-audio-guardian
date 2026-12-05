/* kws_engine.h - streaming keyword spotting: mic PCM -> MFCC frames ->
 * DS-CNN every INFER_EVERY_FRAMES -> threshold / voting / refractory.
 */
#ifndef KWS_ENGINE_H
#define KWS_ENGINE_H

#include <stdint.h>

typedef struct {
    uint8_t  inferred;      /* 1 if the net ran during this poll           */
    uint8_t  gated;         /* 1 if the energy gate skipped this window    */
    int8_t   top;           /* best class of this window (-1 if none)      */
    float    top_p;         /* its probability                             */
    int8_t   accepted;      /* class accepted by the decision logic, or -1 */
    uint32_t feat_us;       /* time of the last MFCC frame                 */
    uint32_t infer_us;      /* time of the last inference                  */
    int      peak_dbfs;     /* loudest sample in the last 1 s              */
    uint32_t overruns;      /* audio ring overruns so far                  */
} kws_result_t;

void kws_engine_reset(void);                     /* restart from "now"      */
void kws_engine_poll(uint32_t now_ms, kws_result_t *r);

#endif
