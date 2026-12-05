/* app_ui.h - room state + what the screen / LEDs / buzzer show for each command */
#ifndef APP_UI_H
#define APP_UI_H

#include <stdint.h>

typedef enum {
    CMD_NONE = 0,
    CMD_FAN_UP,          /* "up"    : fan speed +1 (0..FAN_MAX)                 */
    CMD_FAN_DOWN,        /* "down"  : fan speed -1                               */
    CMD_FAN_CCW,         /* "left"  : fan direction counter-clockwise           */
    CMD_FAN_CW,          /* "right" : fan direction clockwise                   */
    CMD_LIGHT_ON,        /* "on"                                                 */
    CMD_LIGHT_OFF,       /* "off"                                                */
    CMD_CURTAIN_OPEN,    /* "yes"                                                */
    CMD_CURTAIN_CLOSE,   /* "no"                                                 */
    CMD_STOP,            /* "stop"  : EMERGENCY - buzzer, fan 0, motor relay OFF, latched */
    CMD_GO,              /* "go"    : clear emergency + motor relay ON           */
    CMD_COUNT
} cmd_t;

#define FAN_MAX  3

typedef struct {
    uint8_t fan_speed;    /* 0..FAN_MAX              */
    uint8_t fan_ccw;      /* 0 = CW, 1 = CCW         */
    uint8_t light;        /* LED                     */
    uint8_t curtain_open; /* curtain servo           */
    uint8_t motor;        /* relay -> motor          */
    uint8_t emergency;
} room_t;

const room_t *ui_room(void);

void ui_init(void);
void ui_show_command(cmd_t c, uint32_t now_ms); /* call when a command is accepted */
void ui_tick(uint32_t now_ms);                  /* call every main-loop pass       */
int  ui_emergency(void);                        /* 1 while the STOP alarm is latched */

/* small-font (6x8, 53 cols x 30 rows) helpers */
void ui_status(unsigned row, const char *s);   /* text on the current screen colour */
void ui_show_idle(void);                       /* LISTENING / room-state screen     */
void ui_page(const char *title);               /* blank white page with a title     */
void ui_line(unsigned row, const char *s, int ok); /* black if ok, red if not       */

#endif
