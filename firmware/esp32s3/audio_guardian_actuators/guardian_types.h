/* guardian_types.h - shared by the Audio Guardian ESP32-S3 sketches.
 * Types and macros used in function signatures live here because the Arduino
 * IDE inserts automatic function prototypes right after the #includes of a
 * .ino: anything those prototypes use must already be declared.
 */
#pragma once
#include <stdint.h>
#include <esp_now.h>
#ifndef ESP_ARDUINO_VERSION_MAJOR
#include <esp_arduino_version.h>
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

struct Room { int fan, ccw, light, curtain, motor, emergency; };
struct Ramp { int pin, ch, deg, target; uint32_t next_ms; };

/* ESP-NOW receive-callback arguments changed in Arduino-ESP32 core 3.x */
#if ESP_ARDUINO_VERSION_MAJOR >= 3
#define ESPNOW_RX_ARGS const esp_now_recv_info_t *info, const uint8_t *data, int len
#else
#define ESPNOW_RX_ARGS const uint8_t *info, const uint8_t *data, int len
#endif

/* Link settings - must be identical in the bridge and the actuator sketch */
#define GUARDIAN_ESPNOW_CHANNEL 1          /* Wi-Fi channel 1..13              */
#define GUARDIAN_NET_TAG        "AG1"      /* packets without this prefix are ignored */
