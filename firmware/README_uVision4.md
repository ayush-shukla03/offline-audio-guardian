# Building in Keil uVision 4 (MDK 4, ARM Compiler 5)

uVision 4 cannot open `.uvprojx` files, which are uVision 5 projects. So you
create **4 small projects** in v4 and add the existing source files to them.
The code is the same as in the v5 build; only the project files differ.

Projects to create, all saved **in this `ESD Project` folder** so the
relative paths work:

| Project            | Builds                                 | Flash at   |
|--------------------|----------------------------------------|------------|
| `esd_app.uvproj`   | the application                        | 0x08000000 |
| `data1_v4.uvproj`  | weights (`data/blob1_weights.c`)       | 0x08020000 |
| `data2_v4.uvproj`  | tables (`data/blob2_tables.c`)         | 0x08040000 |
| `data3_v4.uvproj`  | golden clip (`data/blob3_clip.c`, optional) | 0x08060000 |

If you already flashed the data images from uVision 5 on this board, they are
still in flash, and you only need `esd_app`. If the app shows **DATA MISSING**,
build and flash the data projects it names.

---

## A. The application: `esd_app.uvproj`

1. **Project → New uVision Project**, save as `esd_app` in `ESD Project`.
2. Device: **STMicroelectronics → STM32F407IG** → OK.
3. "Copy STM32 Startup Code to project folder?" → **Yes**. This gives
   `startup_stm32f4xx.s`.
4. In the Project window, rename **Source Group 1** to **App**. Then add
   groups (right-click Target 1 → Manage Project Items) and their files:

   | Group    | Files |
   |----------|-------|
   | App      | `app\main.c` `app\app_ui.c` `app\clock.c` `app\kws_engine.c` `app\blobs.c` `app\buzzer.c` `app\uart_link.c` |
   | Audio    | `audio\mic_i2s.c` `audio\pdm_filter.c` |
   | KWS      | `kws\kws_features.c` `kws\kws_net.c` |
   | SelfTest | `selftest\selftest.c` |
   | Drivers  | `drivers\GLCD_16bitIF_STM32F4xx.c` |
   | Startup  | `startup_stm32f4xx.s` (already added) and **`uv4\system_stm32f4xx.c`** |

   Do **not** add `kws_weights.c`, `kws_tables.c`, `audio\pdm_tables.c` or
   anything from `data\`. Those are for the data projects or the PC tests.
5. **Options for Target** (Alt+F7):
   - **Target**: Xtal 16.0 MHz (only used by the simulator). Floating Point
     Hardware: **Use FPU**. Tick **Use MicroLIB**. IROM1 start `0x08000000`,
     size **`0x20000`**, so the app can never overlap the data sectors. IRAM1
     keeps its default (`0x20000000`, `0x20000`).
   - **C/C++**: Optimization **Level 2 (-O2)**, "Optimize for Time"
     **un**ticked. Tick **C99 Mode**. Include Paths:
     `.\app;.\audio;.\kws;.\selftest;.\drivers`
   - **Debug**: Use **ULINK2/ME Cortex Debugger** → Settings → set the port
     to SW or JTAG as your board/ULINK is set up.
   - **Utilities**: Use Target Driver for Flash Programming → Settings →
     **Erase Sectors**, Program, Verify, **Reset and Run**. The programming
     algorithm should be **STM32F4xx Flash 1M**. If the list is empty, click
     Add and pick it.
6. Open `startup_stm32f4xx.s` and click the **Configuration Wizard** tab at the
   bottom. Set **Stack Size to 0x00001000**. Leave the heap alone.
7. **F7** (Build), then **F8** (Download).

## B. Each data project (`data1_v4`, `data2_v4`, `data3_v4`)

Repeat for each one, changing the file and the address:

1. **Project → New uVision Project**, save as `data1_v4` in `ESD Project`.
2. Device **STM32F407IG**. "Copy startup code?" → **No**.
3. Add two files to Source Group 1: `data\blob1_weights.c` and
   `data\blob_stub.c`. For data2 use `blob2_tables.c`; for data3 use
   `blob3_clip.c`.
4. **Options for Target**:
   - **Linker**: **un**tick "Use Memory Layout from Target Dialog". Set
     **R/O Base** to `0x08020000` (data2: `0x08040000`, data3: `0x08060000`).
     Leave R/W Base as is. Misc controls: **`--keep=*`**
   - **Debug / Utilities**: same as the app (ULINK2/ME, STM32F4xx Flash 1M,
     **Erase Sectors**), but leave **Reset and Run unticked**.
5. **F7**, then **F8**. The build should say something like
   `Code=24 RO-data=27324` for data1.

Flash order the first time: data1 → data2 → data3 → esd_app. After that, only
esd_app.

---

## Differences from the uVision 5 build
- **System file:** `uv4\system_stm32f4xx.c` replaces the RTE system file. It
  only enables the FPU; `app/clock.c` sets the 168 MHz clock from HSI in
  `main()`. It now also works when the startup code has already started a
  PLL.
- **Compiler:** ARM Compiler 5 (armcc) instead of 6. The code is plain C99 and
  uses no compiler-specific features except `__attribute__((aligned, used))`,
  which armcc supports.
- **Device headers:** register-field macros missing from older MDK 4 device
  headers are written as plain bit shifts, or come from fall-backs in
  `app/board_pins.h`.
- **Not tried:** I couldn't test this with armcc or MDK 4 itself. If a build
  fails, paste the Build Output.
