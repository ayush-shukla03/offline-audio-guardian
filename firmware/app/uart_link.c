/* uart_link.c - see uart_link.h
 * USART1 is on APB2 (84 MHz).  BRR = 84 MHz / 115200 = 729 (oversampling 16).
 * Transmit is interrupt driven from a ring buffer, so the main loop never
 * waits for the UART.  If the ring is full the line is dropped.
 */
#include <stdio.h>
#include "stm32f4xx.h"
#include "board_pins.h"
#include "uart_link.h"

#define TX_RING 1024u
static char tx_buf[TX_RING];
static volatile uint32_t tx_head, tx_tail;      /* head: next write, tail: next send */

static void gpio_af7(GPIO_TypeDef *port, uint32_t pin, int pullup)
{
    port->MODER   = (port->MODER   & ~(3UL << (2 * pin))) | (2UL << (2 * pin));
    port->OSPEEDR = (port->OSPEEDR & ~(3UL << (2 * pin))) | (1UL << (2 * pin));
    port->OTYPER &= ~(1UL << pin);
    port->PUPDR   = (port->PUPDR   & ~(3UL << (2 * pin))) | ((pullup ? 1UL : 0UL) << (2 * pin));
    port->AFR[pin >> 3] = (port->AFR[pin >> 3] & ~(0xFUL << (4 * (pin & 7))))
                        | (7UL << (4 * (pin & 7)));
}

void link_init(void)
{
    RCC->AHB1ENR |= GPIO_CLK_BIT(LINK_TX_PORT) | GPIO_CLK_BIT(LINK_RX_PORT);
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;

    gpio_af7(LINK_TX_PORT, LINK_TX_PIN, 0);
    gpio_af7(LINK_RX_PORT, LINK_RX_PIN, 1);

    USART1->CR1 = 0;
    USART1->CR2 = 0;
    USART1->CR3 = 0;
    USART1->BRR = (84000000U + LINK_BAUD / 2U) / LINK_BAUD;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;

    NVIC_SetPriority(USART1_IRQn, 3);          /* below the mic DMA (1) */
    NVIC_EnableIRQ(USART1_IRQn);
}

static void put_str(const char *s)
{
    uint32_t n = 0, head = tx_head, i;
    while (s[n]) n++;
    if (TX_RING - 1u - (head - tx_tail) < n) return;        /* no room: drop line */
    for (i = 0; i < n; i++) tx_buf[(head + i) & (TX_RING - 1u)] = s[i];
    tx_head = head + n;
    USART1->CR1 |= USART_CR1_TXEIE;                          /* start/continue sending */
}

void USART1_IRQHandler(void)
{
    if ((USART1->SR & USART_SR_TXE) && (USART1->CR1 & USART_CR1_TXEIE)) {
        if (tx_tail != tx_head) {
            USART1->DR = (uint8_t)tx_buf[tx_tail & (TX_RING - 1u)];
            tx_tail++;
        } else {
            USART1->CR1 &= ~USART_CR1_TXEIE;
        }
    }
    if (USART1->SR & (USART_SR_RXNE | USART_SR_ORE))
        (void)USART1->DR;                                     /* nothing is received yet */
}

void link_send_state(const room_t *r)
{
    char body[40], line[52];
    unsigned i;
    uint8_t x = 0;
    snprintf(body, sizeof body, "S,%u,%u,%u,%u,%u,%u", r->fan_speed, r->fan_ccw, r->light,
             r->curtain_open, r->motor, r->emergency);
    for (i = 0; body[i]; i++) x ^= (uint8_t)body[i];
    snprintf(line, sizeof line, "$%s*%02X\r\n", body, x);
    put_str(line);
}

void link_log(const char *s)
{
    char line[80];
    snprintf(line, sizeof line, "#%s\r\n", s);
    put_str(line);
}
