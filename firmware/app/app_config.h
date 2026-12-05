/* app_config.h - every tunable of the Offline Audio Guardian firmware */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* ---------------- audio source ------------------------------------------- */
#define USE_MIC              1      /* 0 = no mic (self-test only), 1 = on-board PDM mic */
#define MIC_GAIN             8.0f   /* linear gain after PDM decimation.
                                       Tune with the "pk" readout on screen:
                                       aim for about -12 dBFS peaks when you
                                       speak a command at normal distance
                                       (the golden training clips peak at
                                       about -10 to -17 dBFS).                 */
#define MIC_I2S_CKPOL        1      /* I2S clock polarity (0/1).  1 = what ST's
                                       STM32F4-Discovery recorder uses for the
                                       same mic with LR tied low.  If pk sits
                                       near 0 dBFS in silence, try 0.          */

/* ---------------- recogniser timing -------------------------------------- */
#define INFER_EVERY_FRAMES   12     /* 12 x 20 ms = 240 ms between inferences   */
#define VAD_PEAK_DBFS        (-50)  /* skip inference when the last 1 s never
                                       peaks above this (energy gate).  Set to
                                       (-100) to disable the gate.             */

/* ---------------- decision logic ----------------------------------------
   ML hand-off V1 says threshold and voting are not finalised: these are
   starting values to tune on the board.                                     */
#define KWS_THRESHOLD        0.70f  /* softmax probability to count a vote     */
#define KWS_VOTES            2      /* consecutive windows that must agree     */
#define KWS_REFRACTORY_MS    1200   /* ignore new commands for this long after one */

/* ---------------- buzzer (STOP only) ------------------------------------ */
#define BUZZER_HZ            2500   /* square-wave frequency on the buzzer pin */

/* ---------------- ESP32-S3 link ------------------------------------------ */
#define LINK_HEARTBEAT_MS    1000   /* resend the state at least this often      */
#define LINK_LOG_DETECTIONS  1      /* also send "#..." log lines (ESP32 ignores) */

/* ---------------- label -> command map ----------------------------------
   Index = model output class (ml_handoff/labels.txt order):
   _silence_ _unknown_ yes no up down left right on off stop go           */
#define KWS_CMD_MAP { \
    CMD_NONE,          /* _silence_ */ \
    CMD_NONE,          /* _unknown_ */ \
    CMD_CURTAIN_OPEN,  /* yes       */ \
    CMD_CURTAIN_CLOSE, /* no        */ \
    CMD_FAN_UP,        /* up        */ \
    CMD_FAN_DOWN,      /* down      */ \
    CMD_FAN_CCW,       /* left      */ \
    CMD_FAN_CW,        /* right     */ \
    CMD_LIGHT_ON,      /* on        */ \
    CMD_LIGHT_OFF,     /* off       */ \
    CMD_STOP,          /* stop      */ \
    CMD_GO             /* go        */ }

#endif
