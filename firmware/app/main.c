#include <stdio.h>
#include "stm32f4xx.h"
#include "GLCD.h"
#include "board_pins.h"
#include "app_config.h"
#include "app_ui.h"
#include "clock.h"
#include "kws_engine.h"
#include "kws_net.h"
#include "mic_i2s.h"
#include "selftest.h"
#include "blobs.h"
#include "uart_link.h"

static volatile uint32_t g_ms;
void SysTick_Handler(void) { g_ms++; }

static uint8_t btn_idle;

static uint8_t btn_raw(void)
{
    return (USER_BTN_PORT->IDR >> USER_BTN_PIN) & 1U;
}

static void btn_init(void)
{
    RCC->AHB1ENR |= GPIO_CLK_BIT(USER_BTN_PORT);
    (void)RCC->AHB1ENR;
    USER_BTN_PORT->MODER &= ~(3UL << (2 * USER_BTN_PIN));
    USER_BTN_PORT->PUPDR &= ~(3UL << (2 * USER_BTN_PIN));
    // read the idle level instead of assuming the polarity
    btn_idle = btn_raw();
}

static uint8_t btn_pressed_edge(uint32_t now)
{
    static uint8_t held;
    static uint32_t t_change;
    uint8_t pressed = (btn_raw() != btn_idle);
    if (pressed != held && (now - t_change) > 30U) {
        held = pressed;
        t_change = now;
        return pressed;
    }
    return 0;
}

static const cmd_t cmd_map[KWS_CLASSES] = KWS_CMD_MAP;

int main(void)
{
    enum { LISTEN, SELFTEST } mode = LISTEN;
    uint32_t next_info = 0, next_beat = 0;
    char line[54];

    clock_init_168mhz();
    SysTick_Config(SystemCoreClock / 1000U);
    cycles_init();

    GLCD_Init();
    btn_init();
    ui_init();
    link_init();
    link_send_state(ui_room());

    // weights/tables are flashed separately (32KB limit), check they're actually there
    if (!blob_ok(1) || !blob_ok(2)) {
        ui_page("DATA MISSING");
        ui_line(5, blob_ok(1) ? "data1_weights: ok" : "data1_weights: NOT FLASHED / OLD", blob_ok(1));
        ui_line(7, blob_ok(2) ? "data2_tables : ok" : "data2_tables : NOT FLASHED / OLD", blob_ok(2));
        ui_line(10, "Open that data*.uvprojx in uVision,", 1);
        ui_line(11, "Build (F7), then Flash > Download (F8).", 1);
        ui_line(12, "then reopen esd_project and Download.", 1);
        for (;;) {}
    }

#if USE_MIC
    mic_init(MIC_GAIN);
    mic_start();
#else
    ui_status(27, "USE_MIC = 0: press USER for the self-test");
#endif
    kws_engine_reset();

    for (;;) {
        uint32_t now = g_ms;

        if (btn_pressed_edge(now) && !ui_emergency()) {   // no self-test while the alarm is on
            if (mode == LISTEN) {
                mode = SELFTEST;
                selftest_run();
            } else {
                mode = LISTEN;
                ui_show_idle();
                kws_engine_reset();
            }
        }

        if (mode == LISTEN) {
#if USE_MIC
            kws_result_t r;
            kws_engine_poll(now, &r);

            if (r.accepted >= 0) {
                cmd_t c = cmd_map[r.accepted];
                int ignored = ui_emergency() && c != CMD_GO;
                if (c != CMD_NONE) {
                    ui_show_command(c, now);
                    // push it straight away, don't wait for the heartbeat
                    link_send_state(ui_room());
                    next_beat = now + LINK_HEARTBEAT_MS;
                }
                snprintf(line, sizeof line, "ACCEPTED: %s%s", kws_labels[r.accepted],
                         c == CMD_NONE ? "  (no action)" : (ignored ? "  (ignored - say GO)" : ""));
                ui_status(26, line);
#if LINK_LOG_DETECTIONS
                link_log(line);
#endif
            }
            if (r.inferred) {
                snprintf(line, sizeof line, "heard: %-9s %3d%%", kws_labels[r.top],
                         (int)(r.top_p * 100.0f + 0.5f));
                ui_status(27, line);
#if LINK_LOG_DETECTIONS
                link_log(line);
#endif
            }
            if ((int32_t)(now - next_info) >= 0) {
                next_info = now + 500;
                snprintf(line, sizeof line, "pk %4d dBFS  mfcc %lu us  net %lu ms  ovr %lu%s",
                         r.peak_dbfs, (unsigned long)r.feat_us,
                         (unsigned long)(r.infer_us / 1000), (unsigned long)r.overruns,
                         r.gated ? "  gate" : "");
                ui_status(28, line);
            }
#endif
            ui_tick(now);
        }

        if ((int32_t)(now - next_beat) >= 0) {
            next_beat = now + LINK_HEARTBEAT_MS;
            link_send_state(ui_room());
        }
    }
}
