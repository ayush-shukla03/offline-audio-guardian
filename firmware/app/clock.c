/* clock.c
 *
 * The uVision 5 RTE system_stm32f4xx.c leaves the core on the 16 MHz HSI; an
 * MDK 4 one may already run a PLL from the crystal.  Either way this sets
 * a known 168 MHz.  The model needs
 * the full 168 MHz.  The PLL is fed from HSI so no crystal value has to be
 * assumed:  HSI 16 MHz / M 16 = 1 MHz  x N 336 = 336 MHz VCO
 *           / P 2 = 168 MHz SYSCLK,  / Q 7 = 48 MHz.
 * The PLL input (1 MHz) is shared with PLLI2S (see audio/mic_i2s.c).
 */
#include "stm32f4xx.h"
#include "clock.h"
#include "board_pins.h"   /* header fall-backs */

void clock_init_168mhz(void)
{
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY)) {}

    /* Run from HSI while the PLL is reprogrammed: the PLL cannot be switched
       off while it is the system clock (an MDK 4 / ST system_stm32f4xx.c may
       already have started it). */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_HSI;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI) {}

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_VOS;                                 /* scale 1 for 168 MHz */

    FLASH->ACR = FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_5WS;

    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2))
              | RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;

    RCC->CR &= ~RCC_CR_PLLON;
    while (RCC->CR & RCC_CR_PLLRDY) {}
    RCC->PLLCFGR = (16U << 0)          /* PLLM */
                 | (336U << 6)         /* PLLN */
                 | (0U << 16)          /* PLLP: 0 -> P = 2 */
                 | RCC_PLLCFGR_PLLSRC_HSI
                 | (7U << 24);         /* PLLQ */
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY)) {}

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {}

    SystemCoreClockUpdate();
}

void cycles_init(void)
{
    CoreDebug->DEMCR |= (1UL << 24)  /* TRCENA */;
    DWT->CYCCNT = 0;
    DWT->CTRL |= 1UL  /* CYCCNTENA */;
}

uint32_t cycles_now(void)            { return DWT->CYCCNT; }
uint32_t cycles_to_us(uint32_t cyc)  { return cyc / (SystemCoreClock / 1000000U); }
