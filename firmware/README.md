# Offline Audio Guardian on the MCBSTM32F400 (Keil uVision 5, ARM Compiler 6)

> **Using uVision 4?** See `README_uVision4.md`.

## Unlicensed Keil (32 KB limit): 1 app project + 3 data projects

The unlicensed linker refuses any image over 32 KB, and the weights alone are
27 KB. So the constant data is built by **3 small separate projects**, each
under 32 KB and writing its own flash sectors. They have to be separate
projects because uVision shares one file tree across all targets of a project.

| Project file             | Contents                                   | Flash address | Size   |
|--------------------------|--------------------------------------------|---------------|--------|
| `esd_project.uvprojx`    | the application code (-Os, MicroLIB)       | 0x08000000    | ~22 KB |
| `data1_weights.uvprojx`  | DS-CNN weights                             | 0x08020000    | 27 KB  |
| `data2_tables.uvprojx`   | MFCC + PDM tables, golden int8 tensors     | 0x08040000    | 23 KB  |
| `data3_clip.uvprojx`     | one golden WAV (optional, self-test part B)| 0x08060000    | 31 KB  |

**First time (each data project once):**
1. Open `data1_weights.uvprojx`. In **Options → Utilities → Settings → Flash
   Download**, select **Erase Sectors** (*not* Erase Full Chip). Build (F7),
   then Download (F8).
2. Do the same for `data2_tables.uvprojx` and, optionally, `data3_clip.uvprojx`.
3. Open `esd_project.uvprojx`, check Erase Sectors there too, then Build and
   Download. From now on this is the only project you rebuild.

At start-up the app checks each data image's CRC. If one is missing or out of
date, the screen says DATA MISSING and names it. Re-flash the data projects
only after running `tools/gen_blobs.py` (that is, after a new model).

The data projects have no startup code. `data/blob_stub.c` provides
`Reset_Handler`/`__Vectors` in case the linker line asks for them, and
`--keep=*` (Linker → Misc controls) stops the linker discarding the data.

## Folder layout

```
ESD Project/
├── esd_project.uvprojx / .uvoptx     <- the app: open this in uVision 5
├── data1_weights / data2_tables / data3_clip .uvprojx  <- flash each once
├── RTE/                              CMSIS + Device startup (managed by uVision)
│   └── Device/STM32F407IGHx/startup_stm32f407xx.s   (stack raised to 0x1000)
├── app/                              group "App"
│   ├── main.c            main loop: mic -> engine -> UI, USER button = self-test
│   ├── app_config.h      ALL tunables: mic gain, threshold, votes, label->command map
│   ├── kws_engine.c/.h   streaming MFCC frames, inference every 240 ms, voting
│   ├── clock.c/.h        168 MHz from HSI (RTE leaves you at 16 MHz), DWT timing
│   ├── app_ui.c/.h       screen colours / LED patterns (+ status lines)
│   └── board_pins.h      every pin (LCD backlight, button, LEDs, mic)
├── audio/                            group "Audio"
│   ├── mic_i2s.c/.h      I2S2 master-RX (PI1 clock, PC3 data) + DMA1 Stream3, PCM ring
│   ├── pdm_filter.c/.h   PDM 1.024 MHz -> PCM 16 kHz (sinc^4 /16 + FIR /4)
│   └── pdm_tables.c/.h   GENERATED (tools/gen_pdm.py)
├── kws/                              group "KWS"
│   ├── kws_features.c/.h MFCC exactly per ml_handoff/FEATURE_SPEC.md
│   ├── kws_tables.c/.h   GENERATED: Hann, twiddles, mel weights, DCT, norm
│   ├── kws_net.c/.h      int8 DS-CNN with TFLite integer arithmetic
│   └── kws_weights.c/.h  GENERATED from kws_int8.tflite
│   (kws_weights.c, kws_tables.c, audio/pdm_tables.c are NOT in any target:
│    their data goes into data/blob*.c; the host tests still use them)
├── selftest/                         group "SelfTest"
│   └── selftest.c/.h     golden tensors through the net (+ golden WAV through MFCC)
├── data/                             used only by the data*.uvprojx projects
│   ├── blob1_weights.c  blob2_tables.c  blob3_clip.c   GENERATED (tools/gen_blobs.py)
│   └── blob_stub.c       dummy Reset_Handler for the data-only images
│   (app/blob_map.h       GENERATED: where every array sits in flash)
├── drivers/                          group "Drivers"
│   ├── GLCD_16bitIF_STM32F4xx.c  (delay loop made volatile, DELAY_2N 18 -> 19)
│   └── GLCD.h  Font_6x8_h.h  Font_16x24_h.h
├── ml_handoff/           teammate's files, unchanged (NOT compiled)
└── tools/                Python: generators + host tests (NOT compiled)
```

Not used: `ml_handoff/kws_model_data.cc/.h`, a TFLM flatbuffer array (the
weights now come from `kws_weights.c`), and the old `main_with_glcd.c` (ADC lab).

## Opening / building

1. Unzip anywhere and open `esd_project.uvprojx`. The groups App, Audio, KWS,
   SelfTest and Drivers and the include path are already set up.
2. *Options for Target → C/C++ (AC6)*: Optimization should show **-Os
   balanced**, and Target → **Use MicroLIB** should be ticked. Both keep the
   code under 32 KB. (-O0 would be too slow and -O2 too big.)
3. Flash the data projects and then the app, as described at the top.

## Using it

- **Boot**: shows LISTENING. The mic is running.
- **USER button (PG15)**: runs the **self-test**. Part A runs the network on the 8
  golden int8 inputs and checks the predicted word and the int8 output (±1).
  Part B runs MFCC and the network on the golden WAV in `data3_clip`. The
  screen also shows the network and MFCC times (your latency numbers). Press
  again to go back to listening.
  **Run this first.** It checks the whole C pipeline without the mic.
- **Status rows** at the bottom while listening:
  - `heard:` the top class of the last window, with its probability
  - `pk`: the loudest sample in the last second (dBFS), plus MFCC/network time
    and ring overruns
- **Commands**: see `esp32s3/README_ESP32.md`. In short: up/down = fan speed,
  left/right = fan direction, on/off = light, yes/no = curtain, go = motor on,
  stop = emergency (buzzer, fan 0, motor off, latched until "go"). The STM32
  shows the room state on the LCD and sends it to the ESP32-S3 actuator board
  over USART1 (PB6 → ESP32 GPIO18, 115200 baud).
- **Buzzer**: an external buzzer on **PF6**, which is **expansion header
  PortF0 pin 7** (buzzer −  to GND). It gets a 2.5 kHz square wave, so passive
  and active buzzers both sound. Use a transistor if your buzzer draws more
  than a few mA.
- **Decision logic**: a word is accepted when probability ≥ 0.70 in 2
  windows in a row, with a 1.2 s lockout afterwards. _silence_ and _unknown_
  are never accepted. There is also an energy gate: no inference while the
  last second stays below −50 dBFS. These are starting values. The ML hand-off
  says threshold and voting are not finalised yet.

## Bringing up the mic (in this order)

1. The self-test passes on all 8 clips.
2. Stay quiet and watch `pk`. It should sit low (around −60 to −40 dBFS). If
   it reads about 0 dBFS with nobody talking, flip `MIC_I2S_CKPOL` in
   `app_config.h`. The edge the MP45DT02 drives data on depends on how its
   L/R pin is strapped, and I couldn't confirm that.
3. Say a command at your demo distance. Adjust `MIC_GAIN` until peaks land
   around **−12 dBFS** (the golden training clips peak at −10 to −17 dBFS). The
   model's first MFCC coefficient is a loudness term, so the level matters.
4. If `pk` never changes, check the mic nets on your copy of the schematic.
   `board_pins.h` uses PI1 = clock (jumper J7) and PC3 = data (jumper J5), AF5;
   both jumpers must be fitted. The CS42L52 codec is never initialised.

## What was verified (on a PC, `tools/`)

- `host_test.py .. blob`: the same checks, with every array read through
  `blob_map.h` from the exact bytes in `data/blob*.c`, including the CRC check.
- `host_test.py`: the C network matches the TFLite reference kernels **bit for
  bit** (200 random inputs and all golden clips). C MFCC vs golden `mfcc_raw`
  max error is about 1e-4. The quantised input matches on 3919 of 3920 values.
  All 8 golden clips get the right label.
- `host_test_pdm.py`: golden WAV → simulated PDM mic → `pdm_filter.c` →
  MFCC → network. All 8 labels survive, with SNR ≥ 22 dB below 4 kHz.
- Every firmware file cross-compiles for Cortex-M4F (clang) with no warnings.
  App code is about 18 KB at -Os plus MicroLIB. The data images are 27, 23 and
  31 KB. RAM use is about 47 KB plus a 4 KB stack.
- **Not yet checked on hardware**: real timings, the mic pin/edge/gain, and
  whether the LCD timing holds at 168 MHz.

## When the ML side sends a new model

```
cd tools
python3 gen_model.py ../ml_handoff ../kws        # weights + feature tables
python3 gen_pdm.py ../audio                      # PDM filter tables (only if changed)
python3 gen_blobs.py ..                          # data/blob*.c + app/blob_map.h
python3 host_test.py .. && python3 host_test.py .. blob   # both must print PASS
```
Then re-flash the data projects and the app (blob_map.h has the new CRCs).
```
```
(Needs `pip install ai-edge-litert tflite numpy scipy`.) `gen_model.py` stops
if the network shape is no longer CONV → 4×[DW+PW] → MEAN → FC → SOFTMAX.
