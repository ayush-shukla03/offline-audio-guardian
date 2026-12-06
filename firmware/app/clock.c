#include "stm32f4xx.h"
#include "clock.h"
#include "board_pins.h"

void clock_init_168mhz(void)
{
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY)) {}

    // get off the PLL first, can't reconfigure it while it's driving sysclk
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_HSI;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI) {}

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_VOS;

    // 5 wait states needed at 168MHz
    FLASH->ACR = FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_5WS;

    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2))
              | RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;

    RCC->CR &= ~RCC_CR_PLLON;
    while (RCC->CR & RCC_CR_PLLRDY) {}
    // HSI 16MHz / 16 * 336 / 2 = 168MHz, /7 = 48MHz
    RCC->PLLCFGR = (16U << 0)
                 | (336U << 6)
                 | (0U << 16)
                 | RCC_PLLCFGR_PLLSRC_HSI
                 | (7U << 24);
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY)) {}

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {}

    SystemCoreClockUpdate();
}

void cycles_init(void)
{
    CoreDebug->DEMCR |= (1UL << 24);
    DWT->CYCCNT = 0;
    DWT->CTRL |= 1UL;
}

uint32_t cycles_now(void)            { return DWT->CYCCNT; }
uint32_t cycles_to_us(uint32_t cyc)  { return cyc / (SystemCoreClock / 1000000U); }
