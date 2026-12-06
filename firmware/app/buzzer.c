#include "stm32f4xx.h"
#include "board_pins.h"
#include "app_config.h"
#include "buzzer.h"

void buzzer_init(void)
{
    const uint32_t pin = BUZZER_PIN;
    uint32_t arr = 1000000U / BUZZER_HZ - 1U;

    RCC->AHB1ENR |= GPIO_CLK_BIT(BUZZER_PORT);
    RCC->APB2ENR |= RCC_APB2ENR_TIM10EN;
    (void)RCC->APB2ENR;

    BUZZER_PORT->MODER   = (BUZZER_PORT->MODER & ~(3UL << (2 * pin))) | (2UL << (2 * pin));
    BUZZER_PORT->OTYPER &= ~(1UL << pin);
    BUZZER_PORT->PUPDR   = (BUZZER_PORT->PUPDR & ~(3UL << (2 * pin))) | (2UL << (2 * pin));
    BUZZER_PORT->AFR[pin >> 3] = (BUZZER_PORT->AFR[pin >> 3] & ~(0xFUL << (4 * (pin & 7))))
                               | (3UL << (4 * (pin & 7)));

    TIM10->CR1   = 0;
    // TIM10 runs at 168MHz, /168 = 1MHz tick
    TIM10->PSC   = 167U;
    TIM10->ARR   = arr;
    TIM10->CCR1  = (arr + 1U) / 2U;
    // PWM mode 1, 50% duty. square wave works for passive and active buzzers
    TIM10->CCMR1 = (6U << 4)    | TIM_CCMR1_OC1PE;
    TIM10->CCER  = 0;
    TIM10->EGR   = TIM_EGR_UG;
    TIM10->CR1   = TIM_CR1_ARPE | TIM_CR1_CEN;
}

void buzzer_set(int on)
{
    if (on) TIM10->CCER |=  TIM_CCER_CC1E;
    else    TIM10->CCER &= ~TIM_CCER_CC1E;
}
