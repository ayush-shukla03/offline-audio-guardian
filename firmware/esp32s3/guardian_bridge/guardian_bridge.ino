/*  guardian_bridge.ino  -  ESP32-S3 #1: UART <-> Wi-Fi bridge for the
 *  Offline Audio Guardian.  The STM32 has no Wi-Fi, so this board takes the
 *  STM32's state frames from UART and broadcasts them with ESP-NOW to the
 *  actuator board (ESP32-S3 #2, audio_guardian_actuators.ino).
 *
 *      STM32 PB6 (USART1 TX) --> GPIO18 (RX)      115200 8N1, 3.3 V
 *      STM32 PB7 (USART1 RX) <-- GPIO17 (TX)      optional
 *      STM32 GND             --- GND
 *
 *  Frames: "$S,<fan>,<dir>,<light>,<curtain>,<motor>,<emergency>*XX".  Each
 *  valid frame is sent over the air as "AG1" + frame; a new state is sent
 *  twice (15 ms apart) because ESP-NOW broadcast has no acknowledgement.
 *  '#' log lines from the STM32 are printed on this board's USB serial.
 *  No router, SSID or MAC address needed: both boards just use the same
 *  GUARDIAN_ESPNOW_CHANNEL (guardian_types.h).
 *
 *  Board: "ESP32S3 Dev Module", Arduino-ESP32 core 2.x or 3.x, no libraries.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "guardian_types.h"

static const int PIN_LINK_RX = 18;
static const int PIN_LINK_TX = 17;
static const uint32_t REPEAT_GAP_MS = 15;
static const uint8_t BCAST[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

static char rx_line[96];
static size_t rx_len = 0;
static char last_frame[96] = "";
static bool repeat_pending = false;
static uint32_t repeat_at = 0;
static uint32_t sent = 0, send_err = 0, frames = 0;

static bool frame_ok(const char *line)
{
    if (line[0] != '$') return false;
    const char *star = strchr(line, '*');
    if (!star || strlen(star) < 3) return false;
    uint8_t x = 0;
    for (const char *p = line + 1; p < star; p++) x ^= (uint8_t)*p;
    return (uint8_t)strtoul(star + 1, nullptr, 16) == x;
}

static void air_send(const char *frame)
{
    uint8_t pkt[100];
    size_t tag = strlen(GUARDIAN_NET_TAG), n = strlen(frame);
    if (tag + n > sizeof pkt) return;
    memcpy(pkt, GUARDIAN_NET_TAG, tag);
    memcpy(pkt + tag, frame, n);
    if (esp_now_send(BCAST, pkt, tag + n) == ESP_OK) sent++;
    else send_err++;
}

static void handle_line(const char *line)
{
    if (line[0] == '#') { Serial.println(line); return; }
    if (!frame_ok(line)) { if (line[0]) Serial.printf("bad frame: %s\n", line); return; }
    frames++;
    bool changed = strcmp(line, last_frame) != 0;
    strncpy(last_frame, line, sizeof last_frame - 1);
    air_send(line);
    if (changed) {
        Serial.printf("state -> air: %s\n", line);
        repeat_pending = true;
        repeat_at = millis() + REPEAT_GAP_MS;
    }
}

void setup()
{
    Serial.begin(115200);
    Serial1.begin(115200, SERIAL_8N1, PIN_LINK_RX, PIN_LINK_TX);

    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    esp_wifi_set_channel(GUARDIAN_ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (esp_now_init() != ESP_OK) {
        Serial.println("ESP-NOW init failed");
        return;
    }
    esp_now_peer_info_t peer;
    memset(&peer, 0, sizeof peer);
    memcpy(peer.peer_addr, BCAST, 6);
    peer.channel = GUARDIAN_ESPNOW_CHANNEL;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) Serial.println("add broadcast peer failed");

    Serial.printf("guardian bridge: UART GPIO%d -> ESP-NOW channel %d, MAC %s\n",
                  PIN_LINK_RX, GUARDIAN_ESPNOW_CHANNEL, WiFi.macAddress().c_str());
}

void loop()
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

    if (repeat_pending && (int32_t)(millis() - repeat_at) >= 0) {
        repeat_pending = false;
        air_send(last_frame);
    }

    static uint32_t next_stats = 10000;
    if ((int32_t)(millis() - next_stats) >= 0) {
        next_stats = millis() + 10000;
        Serial.printf("stats: %lu frames from STM32, %lu packets sent, %lu send errors\n",
                      (unsigned long)frames, (unsigned long)sent, (unsigned long)send_err);
    }
}
