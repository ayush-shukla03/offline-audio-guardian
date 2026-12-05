/* board_pins.h - every board-specific pin lives here (Keil MCBSTM32F400) */
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "stm32f4xx.h"

/* ---- Taken from the GLCD driver you were given (GLCD_16bitIF_STM32F4xx.c) ---- */
/* LCD data/control uses FSMC: PD0,1,4,5,8,9,10,14,15  PE7..PE15  PF0  PG12.
   Do NOT use these pins for anything else.                                     */
#define LCD_BL_PORT        GPIOC          /* LCD backlight on PC7 */
#define LCD_BL_PIN         7

/* ---- Buttons (MCBSTM32F200/F400 schematic V1.2, sheet with USER/TAMPER/WAKEUP) ----
   USER   = PG15 (R107, 10k pull-up R84, press -> GND)
   TAMPER = PC13 (R106)        WAKEUP = PA0 (R105)                              */
#define USER_BTN_PORT      GPIOG          /* USER button on PG15  */
#define USER_BTN_PIN       15

/* ---- LEDs (schematic: 74LVC244 buffer -> 680R -> LED -> GND, so active high) ---- */
#define LED_ACTIVE_HIGH    1
#define LED_COUNT          8
#define LED_PORTS_INIT     { GPIOG, GPIOG, GPIOG, GPIOH, GPIOH, GPIOH, GPIOH, GPIOI }
#define LED_PINS_INIT      { 6,     7,     8,     2,     3,     6,     7,     10    }

/* ---- On-board MP45DT02 PDM microphone (schematic sheet with MIC1 / CS42L52) ----
   MIC1 CLK -> jumper J7 (M_CLK)  -> PI1 = I2S2_CK  (AF5)
   MIC1 DO  -> jumper J5 (M_DATA) -> PC3 = I2S2_SD  (AF5)
   MIC1 LR  -> GND via R89 (R66 to 3V3 not placed)
   J5 and J7 MUST be fitted.  PI3 is the codec's SDOUT (via R110), not the mic. */
#define MIC_CLK_PORT       GPIOI          /* PI1 = I2S2_CK -> mic CLK  */
#define MIC_CLK_PIN        1
#define MIC_DATA_PORT      GPIOC          /* PC3 = I2S2_SD <- mic DO   */
#define MIC_DATA_PIN       3

/* ---- Buzzer (external, not on the board) ----
   PF6 is free: it only goes to the expansion header, PortF0 pin 7.  Wire
   buzzer + to PF6 and buzzer - to GND (a header GND pin).  PF6 = TIM10_CH1, AF3.
   A pin can source only a few mA: for a buzzer that needs more, drive it
   through a transistor.                                                       */
#define BUZZER_PORT        GPIOF
#define BUZZER_PIN         6

/* ---- UART link to the ESP32-S3 actuator board: USART1, AF7 ----
   Schematic sheet 8: PB6/PB7 also reach the RS-232 driver through J13/J14.
   For the 3.3 V link to the ESP32, REMOVE the J13 and J14 caps and wire the
   header pins PB6 (PortB2 pin 3) / PB7 (PortB2 pin 4).                      */
#define LINK_TX_PORT       GPIOB          /* PB6 = USART1_TX */
#define LINK_TX_PIN        6
#define LINK_RX_PORT       GPIOB          /* PB7 = USART1_RX */
#define LINK_RX_PIN        7
#define LINK_BAUD          115200U

/* ---- fall-backs for older device headers (MDK 4) ---- */
#ifndef RCC_PLLCFGR_PLLSRC_HSI
#define RCC_PLLCFGR_PLLSRC_HSI  0x00000000U
#endif
#ifndef FLASH_ACR_LATENCY_5WS
#define FLASH_ACR_LATENCY_5WS   0x00000005U
#endif
#ifndef RCC_CFGR_I2SSRC
#define RCC_CFGR_I2SSRC         (1UL << 23)
#endif
#ifndef SPI_I2SPR_ODD
#define SPI_I2SPR_ODD           (1UL << 8)
#endif

/* RCC AHB1 clock-enable bit of a GPIO port (GPIOA = bit 0 ... GPIOI = bit 8) */
#define GPIO_CLK_BIT(port) (1UL << (((uint32_t)(port) - (uint32_t)GPIOA) / 0x400U))

#endif
