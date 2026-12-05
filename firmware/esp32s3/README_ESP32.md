# ESP32-S3 boards: bridge + actuators

```
STM32 ──UART──► ESP32-S3 #1 (guardian_bridge) ──ESP-NOW / Wi-Fi──► ESP32-S3 #2 (audio_guardian_actuators)
```

The STM32 (MCBSTM32F400) still runs the model, the LCD and the STOP buzzer.
ESP32-S3 #1 is only its Wi-Fi radio: it forwards the STM32's state frames
over **ESP-NOW**. That is Espressif's direct board-to-board protocol on the
Wi-Fi radio, so there's no router, SSID, password or MAC address to set up.
ESP32-S3 #2 drives the actuators. Both boards must use the same
`GUARDIAN_ESPNOW_CHANNEL` (in `guardian_types.h`, default channel 1).

| Sketch folder               | Board          | Job |
|-----------------------------|----------------|-----|
| `guardian_bridge/`          | ESP32-S3 #1    | UART from the STM32 → ESP-NOW broadcast |
| `audio_guardian_actuators/` | ESP32-S3 #2    | ESP-NOW → servos, relay, LED (also still accepts a direct UART link on GPIO18) |

Each sketch folder has its own copy of `guardian_types.h`. Keep the two
copies identical.

## Command map (set on the STM32 in `app/app_config.h`, `KWS_CMD_MAP`)

| Word  | Action                           | Actuator on the ESP32-S3 |
|-------|----------------------------------|--------------------------|
| up    | fan speed +1 (0 → 1 → 2 → 3)     | fan servo                |
| down  | fan speed −1                     | fan servo                |
| left  | fan direction CCW                | fan servo                |
| right | fan direction CW                 | fan servo                |
| on    | light on                         | LED                      |
| off   | light off                        | LED                      |
| yes   | curtain open                     | curtain servo            |
| no    | curtain close                    | curtain servo            |
| go    | motor ON (also clears emergency) | relay → motor            |
| stop  | EMERGENCY: fan 0, motor OFF, buzzer + red screen on the STM32, latched until "go" | fan servo + relay |

The model only knows 10 words, so all of them are now used. The motor has no
"off" word except STOP.

## Wiring

**ESP32-S3 #1 (bridge)**

| From                          | To                       | Notes |
|-------------------------------|--------------------------|-------|
| STM32 **PB6** (USART1 TX)     | bridge **GPIO18** (RX)   | 3.3 V logic, direct wire |
| STM32 **PB7** (USART1 RX)     | bridge **GPIO17** (TX)   | optional, nothing sent back yet |
| STM32 **GND**                 | bridge **GND**           | **required** |

**ESP32-S3 #2 (actuators)**: no wire to the STM32 or the bridge.

| ESP32-S3 #2 pin | To                                      |
|-----------------|-----------------------------------------|
| **GPIO4**       | fan servo signal (MG996R)               |
| **GPIO5**       | curtain servo signal (MG996R)           |
| **GPIO6**       | relay module **IN** (COM/NO switch the motor supply) |
| **GPIO7**       | LED anode via 220–330 Ω → LED cathode → GND |
| **GPIO38**      | on-board RGB LED (DevKitC-1 v1.1; nothing to wire) |
| **GND**         | servo supply GND, relay module GND      |

**RGB status LED (GPIO38):** red fast blink = emergency, blue slow blink =
no link from the bridge, white = light ON, dim green = link OK and light OFF.
On a DevKitC-1 **v1.0** the RGB LED is on **GPIO48**: change `PIN_RGB`.
Brightness is set by `RGB_BRIGHT` (0–255, default 40).

**On the MCBSTM32F400:** take the **J13 and J14 caps off** (between the two
D-subs). Then wire to the header pins **PB6 (PortB2 pin 3)**, **PB7 (PortB2
pin 4)** and a **GND** pin. With the caps on, PB6/PB7 also connect to the RS-232
driver. **Never connect the ESP32 to the UART1/3/4 D-sub**: it carries RS-232
voltages that will damage the ESP32.

**Power:**
- Servos (**MG996R** ×2): run them from a separate **5–6 V supply** that can
  deliver a few amps, not the ESP32's 3V3/5V pins. Connect its GND to the
  ESP32 GND. An MG996R can draw over 1 A when it starts or stalls, which resets
  the ESP32 if they share a supply. A large capacitor (e.g. 470–1000 µF)
  across the servo supply helps. The 3.3 V signal from the ESP32 drives them
  directly.
- Relay: use a relay **module** (with a transistor/opto and a flyback diode on
  board), not a bare relay coil on a GPIO. Many modules are **active LOW**: if
  the motor runs when it should be off, set `RELAY_ACTIVE_HIGH = false`.
  Some 5 V modules don't switch reliably from a 3.3 V input; if so, use a 3.3 V
  module or add a transistor.
- Motor: powered through the relay contacts from its own supply.

GPIO 4, 5, 6, 7, 17 and 18 avoid the ESP32-S3 strapping pins (0, 3, 45, 46),
USB (19, 20), the default console UART (43, 44) and the flash/PSRAM pins.

## Software
1. Arduino IDE → Boards Manager → **esp32 by Espressif** (2.x or 3.x both work).
   Board: **ESP32S3 Dev Module**. No extra libraries are needed.
2. Upload `guardian_bridge/guardian_bridge.ino` to **board #1**. Its Serial
   Monitor (115200) shows the STM32's `#heard:` / `#ACCEPTED:` log lines,
   `state -> air: ...` on every change, and a stats line every 10 s.
3. Upload `audio_guardian_actuators/audio_guardian_actuators.ino` to
   **board #2**. Its Serial Monitor shows `state: fan ...` when a state
   arrives. If you see `link lost -> fail-safe`, it isn't receiving: check
   that both boards are powered and on the same channel.
4. Range: ESP-NOW reaches about as far as normal Wi-Fi. If the link drops
   because of interference, try channel 6 or 11 (change
   `GUARDIAN_ESPNOW_CHANNEL` in **both** copies of `guardian_types.h`).

## Settings at the top of the sketch
- `FAN_CONTINUOUS = false` (default, standard MG996R, about 180°): the fan
  servo shows speed and direction as an angle. 90° = off, and each speed step
  moves `FAN_DEG_PER_STEP` = 25° toward CW (above 90°) or CCW (below 90°), so
  speed 3 sits at 165° or 15°. Set `true` only if you have the
  360° / continuous-rotation MG996R; then trim `FAN_STOP_US`.
- `CURTAIN_CLOSED_DEG` / `CURTAIN_OPEN_DEG` (10° / 100°, kept off the end stops).
- `SERVO_STEP_MS`: both servos ramp 1° per 8 ms instead of jumping, which
  keeps the MG996R's current spikes down.
- `SERVO_MIN_US` / `SERVO_MAX_US` (500–2500 µs for 0–180°). If a servo buzzes
  or strains at the ends, narrow this range (e.g. 600–2400).
- `LINK_TIMEOUT_MS`: if no valid frame arrives for 3 s, the fan goes to "off"
  and the motor relay opens. The light and curtain stay where they are.

## The link protocol
UART (STM32 → bridge): `$S,<fan 0-3>,<dir 0=CW 1=CCW>,<light>,<curtain>,<motor>,<emergency>*XX\r\n`.
Over the air (bridge → actuators): the same frame with `AG1` in front, sent
as an ESP-NOW broadcast. A new state is sent twice, 15 ms apart, because
broadcasts aren't acknowledged. The actuator board ignores any ESP-NOW packet
that doesn't start with `AG1`.
XX is the XOR of the characters between `$` and `*`, in hex. The STM32 sends
it on every change and every second. Because the full state is sent each
time, a lost line is fixed by the next one. Lines starting with `#` are log
text.
