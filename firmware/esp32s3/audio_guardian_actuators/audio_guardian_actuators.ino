// ESP32-S3 #2: gets the room state over ESP-NOW (or uart on GPIO18) and drives the actuators
// fan servo GPIO4, curtain servo GPIO5, relay GPIO6, led GPIO7, rgb led GPIO38
// servos are MG996R on their own 5-6V supply, grounds tied together
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "guardian_types.h"

static const int PIN_LINK_RX       = 18;
static const int PIN_LINK_TX       = 17;
static const int PIN_FAN_SERVO     = 4;
static const int PIN_CURTAIN_SERVO = 5;
static const int PIN_RELAY         = 6;
static const int PIN_LED           = 7;
static const int PIN_RGB           = 38;   // onboard rgb on DevKitC-1 v1.1 (48 on v1.0)

static const bool RELAY_ACTIVE_HIGH = true;   // a lot of relay modules are active low, flip if needed
static const bool LED_ACTIVE_HIGH   = true;

// MG996R is positional, so speed/dir is shown as an angle: 90 = off, +-25 deg per step.
// set true if you have the 360 deg version
static const bool FAN_CONTINUOUS    = false;
static const int  FAN_DEG_PER_STEP  = 25;
static const int  FAN_STOP_US       = 1500;
static const int  FAN_STEP_US[4]    = { 0, 120, 250, 400 };

static const int  CURTAIN_CLOSED_DEG = 10;   // kept off the end stops
static const int  CURTAIN_OPEN_DEG   = 100;

static const int  SERVO_STEP_MS = 8;   // ramp 1 deg per step, the MG996R pulls a lot of current if it jumps

static const int  SERVO_MIN_US = 500;
static const int  SERVO_MAX_US = 2500;

static const uint8_t RGB_BRIGHT = 40;

static const uint32_t LINK_TIMEOUT_MS = 3000;

static const int SERVO_HZ = 50, SERVO_BITS = 14;
static const int CH_FAN = 0, CH_CURTAIN = 1;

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
    bool safe = !link_ok || room.emergency;   // lost link or emergency -> fan off, relay open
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

static bool parse_frame(const char *line)
{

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
        Serial.println(line);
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

static portMUX_TYPE air_mux = portMUX_INITIALIZER_UNLOCKED;
static char air_buf[96];
static volatile bool air_new = false;

// runs in the wifi task, just copy the latest frame and deal with it in loop()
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
    // red blink = emergency, blue blink = no link, white = light on, dim green = idle
    if (link_ok && room.emergency) {
        if ((t / 125) & 1) r = RGB_BRIGHT;
    } else if (!link_ok) {
        if ((t / 500) & 1) b = RGB_BRIGHT;
    } else if (room.light) {
        r = g = b = RGB_BRIGHT;
    } else {
        g = RGB_BRIGHT / 8;
    }
    uint32_t c = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    if (c != last) {
        last = c;
        rgb_write(r, g, b);
    }
}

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
    apply_outputs();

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
