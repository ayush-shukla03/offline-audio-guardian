/* mic_i2s.c - see mic_i2s.h
 *
 * Hardware (MCBSTM32F200/F400 schematic V1.2): MP45DT02 CLK <- PI1 (I2S2_CK)
 * through jumper J7, DO -> PC3 (I2S2_SD) through jumper J5, LR tied low (R89).
 * The CS42L52 codec is never initialised.  PI0 (I2S2_WS, codec LRCK) and PI3
 * (codec SDOUT) are left alone: the PDM mic does not use WS.
 *
 * I2S2 runs as master receiver, 16-bit, so it just clocks the mic and shifts in
 * the bit stream.  Bit clock 1.024 MHz = 64 x 16 kHz:
 *   PLLI2S input 1 MHz (shared M = 16, see app/clock.c) x N 128 / R 5 = 25.6 MHz
 *   bit clock = 25.6 MHz / (2*I2SDIV + ODD) = 25.6 / 25 = 1.024 MHz  (DIV 12, ODD 1)
 * DMA1 Stream 3 Channel 0 (SPI2_RX), circular, half/full interrupts every 10 ms.
 */
#include "stm32f4xx.h"
#include "board_pins.h"
#include "app_config.h"
#include "mic_i2s.h"
#include "pdm_filter.h"

#define PCM_PER_HALF   160u                         /* 10 ms of 16 kHz PCM   */
#define WORDS_PER_HALF (PCM_PER_HALF * 4u)          /* 64 PDM bits / sample  */

static uint16_t dma_buf[2 * WORDS_PER_HALF];
static int16_t  ring[MIC_RING_LEN];
static volatile uint32_t written;

static void gpio_af5(GPIO_TypeDef *port, uint32_t pin)
{
    port->MODER   = (port->MODER   & ~(3UL << (2 * pin))) | (2UL << (2 * pin));
    port->OSPEEDR = (port->OSPEEDR & ~(3UL << (2 * pin))) | (2UL << (2 * pin));
    port->PUPDR  &= ~(3UL << (2 * pin));
    port->AFR[pin >> 3] = (port->AFR[pin >> 3] & ~(0xFUL << (4 * (pin & 7))))
                        | (5UL << (4 * (pin & 7)));
}

void mic_init(float gain)
{
    pdm_filter_init(gain);
    written = 0;

    RCC->AHB1ENR |= GPIO_CLK_BIT(MIC_CLK_PORT) | GPIO_CLK_BIT(MIC_DATA_PORT) | RCC_AHB1ENR_DMA1EN;
    RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;
    (void)RCC->APB1ENR;

    gpio_af5(MIC_CLK_PORT, MIC_CLK_PIN);
    gpio_af5(MIC_DATA_PORT, MIC_DATA_PIN);

    /* PLLI2S: N = 128, R = 5 (input is the main PLL input, 1 MHz) */
    RCC->CFGR &= ~RCC_CFGR_I2SSRC;                     /* I2S clock from PLLI2S */
    RCC->CR &= ~RCC_CR_PLLI2SON;
    RCC->PLLI2SCFGR = (128U << 6) | (5U << 28)   /* PLLI2SN, PLLI2SR */;
    RCC->CR |= RCC_CR_PLLI2SON;
    while (!(RCC->CR & RCC_CR_PLLI2SRDY)) {}

    /* I2S2: master receive, Philips, 16-bit data in 16-bit frame */
    SPI2->I2SCFGR = 0;
    SPI2->I2SPR   = 12U | SPI_I2SPR_ODD;               /* MCLK output off */
    SPI2->I2SCFGR = SPI_I2SCFGR_I2SMOD
                  | (3U << 8)       /* master receive */
                  | (MIC_I2S_CKPOL ? SPI_I2SCFGR_CKPOL : 0U);
    SPI2->CR2 = SPI_CR2_RXDMAEN;

    /* DMA1 Stream 3, Channel 0 */
    DMA1_Stream3->CR = 0;
    while (DMA1_Stream3->CR & DMA_SxCR_EN) {}
    DMA1->LIFCR = DMA_LIFCR_CTCIF3 | DMA_LIFCR_CHTIF3 | DMA_LIFCR_CTEIF3
                | DMA_LIFCR_CDMEIF3 | DMA_LIFCR_CFEIF3;
    DMA1_Stream3->PAR  = (uint32_t)&SPI2->DR;
    DMA1_Stream3->M0AR = (uint32_t)dma_buf;
    DMA1_Stream3->NDTR = 2 * WORDS_PER_HALF;
    DMA1_Stream3->FCR  = 0;                            /* direct mode */
    DMA1_Stream3->CR   = (0U << 25)                     /* CHSEL = channel 0 */
                       | DMA_SxCR_PL_1                 /* high priority */
                       | DMA_SxCR_MSIZE_0 | DMA_SxCR_PSIZE_0   /* 16-bit */
                       | DMA_SxCR_MINC | DMA_SxCR_CIRC
                       | DMA_SxCR_HTIE | DMA_SxCR_TCIE;

    NVIC_SetPriority(DMA1_Stream3_IRQn, 1);
    NVIC_EnableIRQ(DMA1_Stream3_IRQn);
}

void mic_start(void)
{
    DMA1_Stream3->CR |= DMA_SxCR_EN;
    SPI2->I2SCFGR |= SPI_I2SCFGR_I2SE;
}

static void push_half(const uint16_t *src)
{
    int16_t pcm[PCM_PER_HALF];
    uint32_t i, w = written;
    pdm_filter_process(src, WORDS_PER_HALF, pcm);
    for (i = 0; i < PCM_PER_HALF; i++)
        ring[(w + i) & (MIC_RING_LEN - 1)] = pcm[i];
    written = w + PCM_PER_HALF;
}

void DMA1_Stream3_IRQHandler(void)
{
    uint32_t isr = DMA1->LISR;
    if (isr & DMA_LISR_HTIF3) {
        DMA1->LIFCR = DMA_LIFCR_CHTIF3;
        push_half(&dma_buf[0]);
    }
    if (isr & DMA_LISR_TCIF3) {
        DMA1->LIFCR = DMA_LIFCR_CTCIF3;
        push_half(&dma_buf[WORDS_PER_HALF]);
    }
    if (isr & (DMA_LISR_TEIF3 | DMA_LISR_DMEIF3 | DMA_LISR_FEIF3))
        DMA1->LIFCR = DMA_LIFCR_CTEIF3 | DMA_LIFCR_CDMEIF3 | DMA_LIFCR_CFEIF3;
}

uint32_t mic_written(void) { return written; }

int mic_read(uint32_t from, int16_t *dst, uint32_t n)
{
    uint32_t i;
    if (written - from > MIC_RING_LEN - PCM_PER_HALF) return 0;     /* overwritten */
    for (i = 0; i < n; i++) dst[i] = ring[(from + i) & (MIC_RING_LEN - 1)];
    /* the ISR may have overwritten part of it while we copied */
    return (written - from) <= MIC_RING_LEN - PCM_PER_HALF;
}
