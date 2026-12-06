#ifndef APP_UI_H
#define APP_UI_H

#include <stdint.h>

typedef enum {
    CMD_NONE = 0,
    CMD_FAN_UP,
    CMD_FAN_DOWN,
    CMD_FAN_CCW,
    CMD_FAN_CW,
    CMD_LIGHT_ON,
    CMD_LIGHT_OFF,
    CMD_CURTAIN_OPEN,
    CMD_CURTAIN_CLOSE,
    CMD_STOP,
    CMD_GO,
    CMD_COUNT
} cmd_t;

#define FAN_MAX  3

typedef struct {
    uint8_t fan_speed;
    uint8_t fan_ccw;
    uint8_t light;
    uint8_t curtain_open;
    uint8_t motor;
    uint8_t emergency;
} room_t;

const room_t *ui_room(void);

void ui_init(void);
void ui_show_command(cmd_t c, uint32_t now_ms);
void ui_tick(uint32_t now_ms);
int  ui_emergency(void);

void ui_status(unsigned row, const char *s);
void ui_show_idle(void);
void ui_page(const char *title);
void ui_line(unsigned row, const char *s, int ok);

#endif
