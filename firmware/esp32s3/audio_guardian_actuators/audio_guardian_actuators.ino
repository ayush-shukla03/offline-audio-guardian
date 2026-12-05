/*  audio_guardian_actuators.ino  -  ESP32-S3 #2: actuator board for the
 *  Offline Audio Guardian (STM32F407 / MCBSTM32F400 runs the keyword model).
 *
 *  Data path:  STM32 --UART--> ESP32-S3 #1 (guardian_bridge.ino)
 *                    --ESP-NOW (Wi-Fi, no router)--> this board.
 *  (A direct UART link from the STM32 to GPIO18 still works as well.)
 *
 *  The STM32 sends the complete room state on every change and once a second:
 *      $S,<fan 0-3>,<dir 0=CW 1=CCW>,<light>,<curtain>,<motor>,<emergency>*XX
 *  XX = XOR of the characters between '$' and '*' (hex).  Lines starting with
 *  '#' are log text from the STM32; they are echoed to the USB serial monitor.
 *
 *  Voice command -> actuator (decided on the STM32, see app/app_config.h):
 *      up / down    fan speed +/-  (0..3)         -> FAN servo
 *      left / right fan direction CCW / CW        -> FAN servo
 *      on / off     light                         -> LED
 *      yes / no     curtain open / close          -> CURTAIN servo
 *      go           motor ON (and clears emergency)-> RELAY -> motor
 *      stop         EMERGENCY: fan 0, motor OFF (buzzer is on the STM32)
 *
 *  Wiring (ESP32-S3 GPIO)                 see esp32s3/README_ESP32.md
 *      (no wire to the STM32 needed when the bridge board is used)
 *      GPIO4   -> fan servo signal     (MG996R, powered from external 5-6 V)
 *      GPIO5   -> curtain servo signal (MG996R, powered from external 5-6 V)
 *      GPIO6   -> relay module IN         (relay contacts switch the motor supply)
 *      GPIO7   -> LED (+ 220-330 ohm resistor) -> GND
 *      GPIO38  -> on-board addressable RGB LED (DevKitC-1 v1.1; v1.0 boards use 48)
 *
 *  RGB LED meaning:  emergency     = red, fast blink
 *                    no link       = blue, slow blink
 *                    light ON      = white
 *                    light OFF     = dim green (link OK, idle)
 *
 *  Board: "ESP32S3 Dev Module" (Arduino-ESP32 core 2.x or 3.x).  No libraries.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "guardian_types.h"

/* ------------------------------- pins ------------------------------------ */
static const int PIN_LINK_RX       = 18;
static const int PIN_LINK_TX       = 17;
static const int PIN_FAN_SERVO     = 4;
static const int PIN_CURTAIN_SERVO = 5;
static const int PIN_RELAY         = 6;
static const int PIN_LED           = 7;
static const int PIN_RGB           = 38;   /* on-board WS2812-type RGB LED */

/* ------------------------------ settings --------------------------------- */
static const bool RELAY_ACTIVE_HIGH = true;   /* many relay modules are active LOW: set false */
static const bool LED_ACTIVE_HIGH   = true;

/* Servos: MG996R.  The standard MG996R is a positional (about 180 degree)
   servo, so the fan's speed and direction are shown as an angle:
       90 deg = fan off, CW = 90 + FAN_DEG_PER_STEP * speed,
       CCW = 90 - FAN_DEG_PER_STEP * speed   (speed 3 -> 15 or 165 deg)
   If yours is the 360-degree (continuous rotation) MG996R, set
   FAN_CONTINUOUS = true: speed/direction then become the pulse offset from
   FAN_STOP_US (trim it until the servo stands still at speed 0).          */
static const bool FAN_CONTINUOUS    = false;
static const int  FAN_DEG_PER_STEP  = 25;
static const int  FAN_STOP_US       = 1500;
static const int  FAN_STEP_US[4]    = { 0, 120, 250, 400 };

static const int  CURTAIN_CLOSED_DEG = 10;     /* kept off the end stops */
static const int  CURTAIN_OPEN_DEG   = 100;

/* Positional servos move at most 1 degree per SERVO_STEP_MS.  The MG996R can
   draw well over 1 A when it jumps to a new angle; ramping keeps the current
   down and the motion smooth.                                              */
static const int  SERVO_STEP_MS = 8;

/* MG996R pulse range used for 0..180 degrees.  Pulses are clamped to this
   range.  If the horn hits its end stop and buzzes at 0 or 180, narrow it
   (e.g. 600..2400).                                                        */
static const int  SERVO_MIN_US = 500;
static const int  SERVO_MAX_US = 2500;

static const uint8_t RGB_BRIGHT = 40;          /* 0..255, the on-board LED is very bright */

static const uint32_t LINK_TIMEOUT_MS = 3000;  /* no valid frame for this long -> fail-safe */

/* ------------------------------ servo PWM (LEDC, 50 Hz) ------------------ */
static const int SERVO_HZ = 50, SERVO_BITS = 14;
static const int CH_FAN = 0, CH_CURTAIN = 1;   /* used by core 2.x only */

static void servo_attach(int pin, int ch)
{
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    (void)ch;
    ledcAttach(pin, SERVO_HZ, SERVO_BITS);
#else
    ledcSetup(ch, SERVO_HZ, SERVO_BITS);
    ledcAttachPin(pin, ch);
#endif
}

static void servo_write_us(int pin, int ch, int us)
{
    uint32_t duty = (uint32_t)us * ((1u << SERVO_BITS) - 1u) / (1000000u / SERVO_HZ);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    (void)ch;
    ledcWrite(pin, duty);
#else
    (void)pin;
    ledcWrite(ch, duty);
#endif
}

static int deg_to_us(int deg)
{
    if (deg < 0) deg = 0;
    if (deg > 180) deg = 180;
    return SERVO_MIN_US + (SERVO_MAX_US - SERVO_MIN_US) * deg / 180;
}

/* ------------------------------ state ------------------------------------ */
static Room room = { 0, 0, 0, 0, 0, 0 };
static bool link_ok = false;
static uint32_t last_frame_ms = 0;
static Ramp fan_ramp     = { PIN_FAN_SERVO,     CH_FAN,     90, 90, 0 };
static Ramp curtain_ramp = { PIN_CURTAIN_SERVO, CH_CURTAIN, CURTAIN_CLOSED_DEG, CURTAIN_CLOSED_DEG, 0 };

static void ramp_tick(Ramp &r)
{
    if (r.deg == r.target || (int32_t)(millis() - r.next_ms) < 0) return;
    r.deg += (r.target > r.deg) ? 1 : -1;
    servo_write_us(r.pin, r.ch, deg_to_us(r.deg));
    r.next_ms = millis() + SERVO_STEP_MS;
}

static void apply_outputs()
{
    bool safe = !link_ok || room.emergency;          /* fail-safe: fan stop, motor off */
    int fan = safe ? 0 : room.fan;
    if (fan < 0) fan = 0;
    if (fan > 3) fan = 3;

    if (FAN_CONTINUOUS) {
        int off = FAN_STEP_US[fan];
        servo_write_us(PIN_FAN_SERVO, CH_FAN, room.ccw ? FAN_STOP_US - off : FAN_STOP_US + off);
    } else {
        fan_ramp.target = 90 + (room.ccw ? -FAN_DEG_PER_STEP : FAN_DEG_PER_STEP) * fan;
    }

    bool motor = !safe && room.motor;
    digitalWrite(PIN_RELAY, (motor == RELAY_ACTIVE_HIGH) ? HIGH : LOW);
    digitalWrite(PIN_LED, ((room.light != 0) == LED_ACTIVE_HIGH) ? HIGH : LOW);
    curtain_ramp.target = room.curtain ? CURTAIN_OPEN_DEG : CURTAIN_CLOSED_DEG;
}

/* ------------------------------ parser ----------------------------------- */
static bool parse_frame(const char *line)
{
    /* $S,f,d,l,c,m,e*XX */
    if (line[0] != '$') return false;
    const char *star = strchr(line, '*');
    if (!star || strlen(star) < 3) return false;
    uint8_t x = 0;
    for (const char *p = line + 1; p < star; p++) x ^= (uint8_t)*p;
    if ((uint8_t)strtoul(star + 1, nullptr, 16) != x) return false;
    if (line[1] != 'S' || line[2] != ',') return false;

    int v[6];
    const char *p = line + 3;
    for (int i = 0; i < 6; i++) {
        char *end;
        long n = strtol(p, &end, 10);
        if (end == p) return false;
        v[i] = (int)n;
        p = end;
        if (i < 5) { if (*p != ',') return false; p++; }
    }
    room = { v[0], v[1], v[2], v[3], v[4], v[5] };
    return true;
}

static void handle_line(const char *line)
{
    if (line[0] == '#') {
        Serial.println(line);                            /* STM32 log -> USB monitor */
    } else if (parse_frame(line)) {
        bool changed = !link_ok;
        last_frame_ms = millis();
        link_ok = true;
        apply_outputs();
        static Room shown = { -1, -1, -1, -1, -1, -1 };
        if (changed || memcmp(&shown, &room, sizeof room) != 0) {
            shown = room;
            Serial.printf("state: fan %d %s | light %d | curtain %d | motor %d | emergency %d\n",
                          room.fan, room.ccw ? "CCW" : "CW", room.light, room.curtain,
                          room.motor, room.emergency);
        }
    } else if (line[0]) {
        Serial.printf("bad frame: %s\n", line);
    }
}

/* ---- source 1: ESP-NOW from the bridge board ----
   The callback runs in the Wi-Fi task: it only copies the newest frame; the
   frame is applied in loop().  Only the newest matters (it is a full state). */
static portMUX_TYPE air_mux = portMUX_INITIALIZER_UNLOCKED;
static char air_buf[96];
static volatile bool air_new = false;

static void espnow_rx(ESPNOW_RX_ARGS)
{
    (void)info;
    size_t tag = strlen(GUARDIAN_NET_TAG);
    if (len <= (int)tag || memcmp(data, GUARDIAN_NET_TAG, tag) != 0) return;
    size_t n = (size_t)len - tag;
    if (n > sizeof(air_buf) - 1) n = sizeof(air_buf) - 1;
    portENTER_CRITICAL(&air_mux);
    memcpy(air_buf, data + tag, n);
    air_buf[n] = 0;
    air_new = true;
    portEXIT_CRITICAL(&air_mux);
}

static void poll_air()
{
    if (!air_new) return;
    char line[96];
    portENTER_CRITICAL(&air_mux);
    memcpy(line, air_buf, sizeof line);
    air_new = false;
    portEXIT_CRITICAL(&air_mux);
    handle_line(line);
}

/* ---- source 2: optional direct UART from the STM32 (GPIO18) ---- */
static char rx_line[96];
static size_t rx_len = 0;

static void poll_uart()
{
    while (Serial1.available()) {
        char ch = (char)Serial1.read();
        if (ch == '\r') continue;
        if (ch != '\n') {
            if (rx_len < sizeof(rx_line) - 1) rx_line[rx_len++] = ch;
            continue;
        }
        rx_line[rx_len] = 0;
        handle_line(rx_line);
        rx_len = 0;
    }
}

/* ------------------------------ RGB status LED --------------------------- */
static void rgb_write(uint8_t r, uint8_t g, uint8_t b)
{
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    rgbLedWrite(PIN_RGB, r, g, b);
#else
    neopixelWrite(PIN_RGB, r, g, b);
#endif
}

static void rgb_tick()
{
    static uint32_t last = 0xFFFFFFFFu;
    uint32_t t = millis();
    uint8_t r = 0, g = 0, b = 0;
    if (link_ok && room.emergency) {
        if ((t / 125) & 1) r = RGB_BRIGHT;                    /* 4 Hz red blink   */
    } else if (!link_ok) {
        if ((t / 500) & 1) b = RGB_BRIGHT;                    /* 1 Hz blue blink  */
    } else if (room.light) {
        r = g = b = RGB_BRIGHT;                               /* white            */
    } else {
        g = RGB_BRIGHT / 8;                                   /* dim green        */
    }
    uint32_t c = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    if (c != last) {                                          /* only on change   */
        last = c;
        rgb_write(r, g, b);
    }
}

/* ------------------------------ Arduino ---------------------------------- */
void setup()
{
    Serial.begin(115200);
    Serial1.begin(115200, SERIAL_8N1, PIN_LINK_RX, PIN_LINK_TX);

    pinMode(PIN_RELAY, OUTPUT);
    pinMode(PIN_LED, OUTPUT);
    servo_attach(PIN_FAN_SERVO, CH_FAN);
    servo_attach(PIN_CURTAIN_SERVO, CH_CURTAIN);
    servo_write_us(PIN_CURTAIN_SERVO, CH_CURTAIN, deg_to_us(curtain_ramp.deg));
    if (FAN_CONTINUOUS) servo_write_us(PIN_FAN_SERVO, CH_FAN, FAN_STOP_US);
    else                servo_write_us(PIN_FAN_SERVO, CH_FAN, deg_to_us(fan_ramp.deg));
    apply_outputs();                                     /* fail-safe until the first frame */

    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    esp_wifi_set_channel(GUARDIAN_ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (esp_now_init() == ESP_OK) esp_now_register_recv_cb(espnow_rx);
    else Serial.println("ESP-NOW init failed");

    Serial.printf("audio guardian actuators: ESP-NOW channel %d (MAC %s), UART GPIO%d\n",
                  GUARDIAN_ESPNOW_CHANNEL, WiFi.macAddress().c_str(), PIN_LINK_RX);
}

void loop()
{
    poll_air();
    poll_uart();

    if (link_ok && millis() - last_frame_ms > LINK_TIMEOUT_MS) {
        link_ok = false;
        apply_outputs();
        Serial.println("link lost -> fail-safe (fan stop, motor off)");
    }

    if (!FAN_CONTINUOUS) ramp_tick(fan_ramp);
    ramp_tick(curtain_ramp);
    rgb_tick();
}
