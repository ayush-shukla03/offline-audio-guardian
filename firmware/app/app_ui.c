/* app_ui.c - room state and what the screen / LEDs / buzzer show
 *
 *   up / down     fan speed +1 / -1 (0..FAN_MAX)
 *   left / right  fan direction CCW / CW
 *   on / off      light on / off
 *   yes / no      curtain open / close
 *   stop          EMERGENCY: red screen, flicker, LEDs flashing, buzzer ON,
 *                 fan speed -> 0, motor relay OFF.  Latched: every other word
 *                 is ignored until "go".
 *   go            clears the emergency (buzzer off) and switches the motor
 *                 relay ON.  Also starts the motor when there is no emergency.
 * The state goes to the ESP32-S3 over USART1 (app/uart_link.c, sent by main.c).
 */
#include <stdio.h>
#include <string.h>
#include "stm32f4xx.h"
#include "GLCD.h"
#include "board_pins.h"
#include "app_ui.h"
#include "buzzer.h"

static const char *const cmd_name[CMD_COUNT] = {
    [CMD_NONE]          = "LISTENING",
    [CMD_FAN_UP]        = "FAN SPEED UP",
    [CMD_FAN_DOWN]      = "FAN SPEED DOWN",
    [CMD_FAN_CCW]       = "FAN DIR: CCW",
    [CMD_FAN_CW]        = "FAN DIR: CW",
    [CMD_LIGHT_ON]      = "LIGHT ON",
    [CMD_LIGHT_OFF]     = "LIGHT OFF",
    [CMD_CURTAIN_OPEN]  = "CURTAIN OPEN",
    [CMD_CURTAIN_CLOSE] = "CURTAIN CLOSE",
    [CMD_STOP]          = "EMERGENCY",
    [CMD_GO]            = "GO: MOTOR ON",
};

/* ------------------------------- room state -------------------------------- */
static room_t room;                 /* all zero at boot: everything off, CW */

const room_t *ui_room(void) { return &room; }
int ui_emergency(void) { return room.emergency; }

/* --------------------------------- LEDs ------------------------------------ */
static GPIO_TypeDef *const led_port[LED_COUNT] = LED_PORTS_INIT;
static const uint8_t       led_pin [LED_COUNT] = LED_PINS_INIT;

static void led_write(uint8_t on)
{
    uint8_t i;
    for (i = 0; i < LED_COUNT; i++) {
        uint8_t level = LED_ACTIVE_HIGH ? on : !on;
        led_port[i]->BSRR = level ? (1UL << led_pin[i])
                                  : (1UL << (led_pin[i] + 16));
    }
}

/* non-blocking pulse engine: n short pulses = "command registered" */
#define PULSE_MS  120
#define PAUSE_MS  600
static uint8_t  pat_pulses, pat_left, pat_repeat, pat_on;
static uint32_t pat_next;

static void led_pattern_start(uint8_t pulses, uint8_t repeat, uint32_t now)
{
    pat_pulses = pulses; pat_left = pulses; pat_repeat = repeat;
    pat_on = 0; pat_next = now;
    led_write(0);
}

static void led_pattern_tick(uint32_t now)
{
    if (pat_pulses == 0 || (int32_t)(now - pat_next) < 0) return;

    if (!pat_on) {
        if (pat_left == 0) {                       /* sequence finished */
            if (!pat_repeat) { pat_pulses = 0; return; }
            pat_left = pat_pulses;
            pat_next = now + PAUSE_MS;
            return;
        }
        pat_on = 1; led_write(1); pat_next = now + PULSE_MS;
    } else {
        pat_on = 0; led_write(0); pat_left--;
        pat_next = now + PULSE_MS;
    }
}

/* ------------------------------- backlight --------------------------------- */
static void backlight(uint8_t on)
{
    LCD_BL_PORT->BSRR = on ? (1UL << LCD_BL_PIN)
                           : (1UL << (LCD_BL_PIN + 16));
}

/* --------------------------------- screen ---------------------------------- */
static uint16_t cur_bg = White, cur_fg = Black;     /* colours of the current screen */

static void draw_centered(unsigned ln, const char *s, uint16_t fg, uint16_t bg)
{
    char buf[21];
    unsigned len = strlen(s), col, i;
    if (len > 20) len = 20;
    col = (20 - len) / 2;
    for (i = 0; i < 20; i++) buf[i] = ' ';                /* clear the whole line */
    memcpy(&buf[col], s, len);
    buf[20] = 0;
    GLCD_SetTextColor(fg);
    GLCD_SetBackColor(bg);
    GLCD_DisplayString(ln, 0, 1, (unsigned char *)buf);
}

static void draw_room(void)                              /* big-font lines 3..6 */
{
    char s[21];
    snprintf(s, sizeof s, "LIGHT   : %s", room.light ? "ON" : "OFF");
    draw_centered(3, s, cur_fg, cur_bg);
    if (room.fan_speed) snprintf(s, sizeof s, "FAN : %u/%u %s", room.fan_speed, FAN_MAX,
                                 room.fan_ccw ? "CCW" : "CW");
    else                snprintf(s, sizeof s, "FAN : OFF (%s)", room.fan_ccw ? "CCW" : "CW");
    draw_centered(4, s, cur_fg, cur_bg);
    snprintf(s, sizeof s, "CURTAIN : %s", room.curtain_open ? "OPEN" : "CLOSED");
    draw_centered(5, s, cur_fg, cur_bg);
    snprintf(s, sizeof s, "MOTOR   : %s", room.motor ? "ON" : "OFF");
    draw_centered(6, s, cur_fg, cur_bg);
}

static uint8_t  flick_on;
static uint32_t flick_next;
#define FLICKER_MS 150

static void leave_emergency_outputs(void)
{
    buzzer_set(0);
    backlight(1);
    pat_pulses = 0;
    led_write(0);
}

void ui_init(void)
{
    uint8_t i;
    RCC->AHB1ENR |= GPIO_CLK_BIT(LCD_BL_PORT);
    for (i = 0; i < LED_COUNT; i++) {
        uint8_t p = led_pin[i];
        RCC->AHB1ENR |= GPIO_CLK_BIT(led_port[i]);
        (void)RCC->AHB1ENR;
        led_port[i]->MODER &= ~(3UL << (2 * p));
        led_port[i]->MODER |=  (1UL << (2 * p));          /* output */
        led_port[i]->OTYPER &= ~(1UL << p);               /* push-pull */
    }
    buzzer_init();
    ui_show_idle();
}

void ui_show_idle(void)
{
    leave_emergency_outputs();
    cur_bg = White; cur_fg = Black;
    GLCD_Clear(White);
    draw_centered(1, cmd_name[CMD_NONE], Black, White);
    draw_room();
}

void ui_show_command(cmd_t c, uint32_t now_ms)
{
    if (c <= CMD_NONE || c >= CMD_COUNT) return;

    if (room.emergency && c != CMD_GO) return;      /* latched: only "go" clears it */

    switch (c) {
    case CMD_FAN_UP:        if (room.fan_speed < FAN_MAX) room.fan_speed++; break;
    case CMD_FAN_DOWN:      if (room.fan_speed > 0)       room.fan_speed--; break;
    case CMD_FAN_CCW:       room.fan_ccw = 1;      break;
    case CMD_FAN_CW:        room.fan_ccw = 0;      break;
    case CMD_LIGHT_ON:      room.light = 1;        break;
    case CMD_LIGHT_OFF:     room.light = 0;        break;
    case CMD_CURTAIN_OPEN:  room.curtain_open = 1; break;
    case CMD_CURTAIN_CLOSE: room.curtain_open = 0; break;
    case CMD_STOP:
        room.emergency = 1;
        room.fan_speed = 0;                               /* fan stops        */
        room.motor = 0;                                   /* relay opens      */
        cur_bg = Red; cur_fg = White;
        GLCD_Clear(Red);
        draw_centered(2, "EMERGENCY", White, Red);
        draw_centered(4, "FAN + MOTOR STOPPED", White, Red);
        draw_centered(6, "SAY \"GO\" TO CLEAR", White, Red);
        buzzer_set(1);                                    /* on until "go" */
        flick_on = 1;
        flick_next = now_ms + FLICKER_MS;
        led_pattern_start(1, 1, now_ms);                  /* all LEDs flashing */
        return;
    case CMD_GO:
        if (room.emergency) {
            room.emergency = 0;
            leave_emergency_outputs();
        }
        room.motor = 1;
        break;
    default: break;
    }

    /* normal command: green screen with the command and the room state */
    cur_bg = Green; cur_fg = Black;
    GLCD_Clear(Green);
    draw_centered(1, cmd_name[c], Black, Green);
    draw_centered(2, "COMMAND REGISTERED", Black, Green);
    draw_room();
    led_pattern_start((uint8_t)c, 0, now_ms);            /* c short pulses */
}

void ui_tick(uint32_t now_ms)
{
    if (room.emergency && (int32_t)(now_ms - flick_next) >= 0) {
        flick_on = !flick_on;
        backlight(flick_on);                              /* flicker via backlight */
        flick_next = now_ms + FLICKER_MS;
    }
    led_pattern_tick(now_ms);
}

/* ------------------------------ small text --------------------------------- */
static void pad_line(char *dst, const char *s)      /* 53 chars, space padded */
{
    unsigned i = 0;
    for (; s[i] && i < 53; i++) dst[i] = s[i];
    for (; i < 53; i++) dst[i] = ' ';
    dst[53] = 0;
}

void ui_status(unsigned row, const char *s)
{
    char buf[54];
    pad_line(buf, s);
    GLCD_SetTextColor(cur_fg);
    GLCD_SetBackColor(cur_bg);
    GLCD_DisplayString(row, 0, 0, (unsigned char *)buf);
}

void ui_page(const char *title)
{
    leave_emergency_outputs();
    cur_bg = White; cur_fg = Black;
    GLCD_Clear(White);
    draw_centered(0, title, Black, White);
}

void ui_line(unsigned row, const char *s, int ok)
{
    char buf[54];
    pad_line(buf, s);
    GLCD_SetTextColor(ok ? Black : Red);
    GLCD_SetBackColor(White);
    GLCD_DisplayString(row, 0, 0, (unsigned char *)buf);
}
