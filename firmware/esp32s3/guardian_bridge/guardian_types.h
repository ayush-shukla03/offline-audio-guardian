#pragma once
#include <stdint.h>
#include <esp_now.h>
#ifndef ESP_ARDUINO_VERSION_MAJOR
#include <esp_arduino_version.h>
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

// types used in function signatures live here because the arduino ide puts its
// auto prototypes right after the includes
struct Room { int fan, ccw, light, curtain, motor, emergency; };
struct Ramp { int pin, ch, deg, target; uint32_t next_ms; };

// esp-now recv callback signature changed in core 3.x
#if ESP_ARDUINO_VERSION_MAJOR >= 3
#define ESPNOW_RX_ARGS const esp_now_recv_info_t *info, const uint8_t *data, int len
#else
#define ESPNOW_RX_ARGS const uint8_t *info, const uint8_t *data, int len
#endif

// keep these the same in both sketches
#define GUARDIAN_ESPNOW_CHANNEL 1
#define GUARDIAN_NET_TAG        "AG1"
