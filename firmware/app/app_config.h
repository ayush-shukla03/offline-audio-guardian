#ifndef APP_CONFIG_H
#define APP_CONFIG_H

// set USE_MIC to 0 to run without the mic (self-test only)
#define USE_MIC              1
#define MIC_GAIN             8.0f   // tune with the pk value on the lcd, aim for about -12 dBFS peaks when talking

#define MIC_I2S_CKPOL        1   // flip this if pk sits near 0 dBFS in a quiet room

#define INFER_EVERY_FRAMES   12   // 12 x 20ms = run the net every 240ms
#define VAD_PEAK_DBFS        (-50)   // below this we don't bother running the net

// threshold/votes/lockout are starting values, still need tuning
#define KWS_THRESHOLD        0.70f
#define KWS_VOTES            2
#define KWS_REFRACTORY_MS    1200

#define BUZZER_HZ            2500

// esp32 link
#define LINK_HEARTBEAT_MS    1000
#define LINK_LOG_DETECTIONS  1

// order has to match labels.txt:
// _silence_ _unknown_ yes no up down left right on off stop go
#define KWS_CMD_MAP { \
    CMD_NONE, \
    CMD_NONE, \
    CMD_CURTAIN_OPEN, \
    CMD_CURTAIN_CLOSE, \
    CMD_FAN_UP, \
    CMD_FAN_DOWN, \
    CMD_FAN_CCW, \
    CMD_FAN_CW, \
    CMD_LIGHT_ON, \
    CMD_LIGHT_OFF, \
    CMD_STOP, \
    CMD_GO               }

#endif
