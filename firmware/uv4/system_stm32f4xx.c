/* system_stm32f4xx.c - minimal CMSIS system file for the uVision 4 / MDK 4
 * build (the uVision 5 build uses the RTE copy instead - do NOT add this file
 * to esd_project.uvprojx).
 *
 * SystemInit() runs from the startup code before main().  It only enables the
 * FPU; app/clock.c sets the 168 MHz clock in main().
 */
#include "stm32f4xx.h"

#ifndef HSE_VALUE
#define HSE_VALUE 25000000U          /* only used if a PLL from HSE is found */
#endif
#define HSI_VALUE_ESD 16000000U

uint32_t SystemCoreClock = HSI_VALUE_ESD;

void SystemInit(void)
{
    SCB->CPACR |= (3UL << 20) | (3UL << 22);       /* CP10, CP11 full access (FPU) */
}

void SystemCoreClockUpdate(void)
{
    static const uint8_t ahb_shift[16] = { 0,0,0,0,0,0,0,0, 1,2,3,4,6,7,8,9 };
    uint32_t sws = (RCC->CFGR >> 2) & 3U, f;

    if (sws == 1U) {
        f = HSE_VALUE;
    } else if (sws == 2U) {
        uint32_t pllcfgr = RCC->PLLCFGR;
        uint32_t m = pllcfgr & 0x3FU;
        uint32_t n = (pllcfgr >> 6) & 0x1FFU;
        uint32_t p = (((pllcfgr >> 16) & 3U) + 1U) * 2U;
        uint32_t src = (pllcfgr & (1UL << 22)) ? HSE_VALUE : HSI_VALUE_ESD;
        f = (src / m) * n / p;
    } else {
        f = HSI_VALUE_ESD;
    }
    SystemCoreClock = f >> ahb_shift[(RCC->CFGR >> 4) & 0xFU];
}
