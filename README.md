# Offline Audio Guardian

Offline keyword-spotting voice controller for assistive room control.
EEE G512 / VLSI Design Contest.

```
MP45DT02 mic ─► STM32F407 (MCBSTM32F400): PDM capture, MFCC, int8 DS-CNN, decision, LCD
                   │ USART1 (PB6 → GPIO18)
                   ▼
              ESP32-S3 #1 (UART → ESP-NOW bridge)
                   │ ESP-NOW, Wi-Fi channel 1
                   ▼
              ESP32-S3 #2: MG996R fan + curtain servos, relay → motor, LED, RGB status LED
```

| Word | Action |
|------|--------|
| up / down | fan speed +1 / −1 (0–3) |
| left / right | fan direction CCW / CW |
| on / off | light on / off |
| yes / no | curtain open / close |
| go | motor on, clears an emergency |
| stop | emergency: buzzer, fan off, motor off, latched until "go" |

## Repository layout

| Folder | Contents |
|--------|----------|
| `firmware/` | Keil µVision projects for the MCBSTM32F400 (`esd_project.uvprojx` = application; `data1_weights`, `data2_tables`, `data3_clip` = flash data images), sources in `app/ audio/ kws/ selftest/ drivers/`, µVision 4 files in `uv4/` |
| `firmware/esp32s3/` | `guardian_bridge/` (ESP32-S3 #1) and `audio_guardian_actuators/` (ESP32-S3 #2) Arduino sketches |
| `firmware/ml_handoff/` | int8 TFLite model, feature spec, golden vectors |
| `firmware/tools/` | Python generators (weights, tables, flash images) and PC tests |
| `report/` | Project report (LaTeX source + PDF) |

Build and flashing instructions: `firmware/README.md`, `firmware/README_uVision4.md`,
`firmware/esp32s3/README_ESP32.md`.

## Team
Ayush Shukla, Harman Kishnadwala, Prashanth Kannan, Shashank Sadashiv, Udyan Mishra
