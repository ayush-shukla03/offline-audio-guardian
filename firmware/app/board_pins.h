#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "stm32f4xx.h"

// pins checked against the MCBSTM32F200/F400 schematic v1.2
#define LCD_BL_PORT        GPIOC
#define LCD_BL_PIN         7

// USER is PG15, PC13 is the TAMPER button
#define USER_BTN_PORT      GPIOG
#define USER_BTN_PIN       15

// leds go through a 74LVC244 buffer, high = on
#define LED_ACTIVE_HIGH    1
#define LED_COUNT          8
#define LED_PORTS_INIT     { GPIOG, GPIOG, GPIOG, GPIOH, GPIOH, GPIOH, GPIOH, GPIOI }
#define LED_PINS_INIT      { 6,     7,     8,     2,     3,     6,     7,     10    }

// MP45DT02: CLK via jumper J7, DO via jumper J5 (both need to be fitted)
#define MIC_CLK_PORT       GPIOI
#define MIC_CLK_PIN        1
#define MIC_DATA_PORT      GPIOC
#define MIC_DATA_PIN       3

// external buzzer on the PortF0 header, pin 7
#define BUZZER_PORT        GPIOF
#define BUZZER_PIN         6

// usart1 to the esp32 bridge. pull the J13/J14 caps and use the header pins,
// the DB9 is rs232 levels
#define LINK_TX_PORT       GPIOB
#define LINK_TX_PIN        6
#define LINK_RX_PORT       GPIOB
#define LINK_RX_PIN        7
#define LINK_BAUD          115200U

// older MDK4 device headers don't have these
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

#define GPIO_CLK_BIT(port) (1UL << (((uint32_t)(port) - (uint32_t)GPIOA) / 0x400U))

#endif
