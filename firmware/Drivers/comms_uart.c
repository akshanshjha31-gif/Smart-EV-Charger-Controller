/**
 * @file    comms_uart.c
 * @brief   Interrupt-driven USART1 with RX/TX ring buffers. See comms_uart.h for the
 *          concurrency model.
 *
 * The HAL is used for clock, GPIO and UART initialisation only. The ISR accesses the
 * registers directly: it is short, it handles one byte per interrupt, and it avoids the
 * HAL's per-transfer state machine, which does not suit continuous reception.
 */
#include "comms_uart.h"

#include <string.h>

#include "stm32f1xx_hal.h"

#define RX_MASK (COMMS_RX_BUF_SIZE - 1u)
#define TX_MASK (COMMS_TX_BUF_SIZE - 1u)

#if (COMMS_RX_BUF_SIZE & RX_MASK) != 0u || (COMMS_TX_BUF_SIZE & TX_MASK) != 0u
#error "UART buffer sizes must be powers of two"
#endif

static UART_HandleTypeDef s_huart;

static volatile uint8_t  s_rx_buf[COMMS_RX_BUF_SIZE];
static volatile uint16_t s_rx_head;     /* written by ISR  */
static volatile uint16_t s_rx_tail;     /* written by main */
static volatile uint32_t s_rx_dropped;  /* written by ISR  */
static volatile uint32_t s_rx_errors;   /* written by ISR  */

static volatile uint8_t  s_tx_buf[COMMS_TX_BUF_SIZE];
static volatile uint16_t s_tx_head;     /* written by main */
static volatile uint16_t s_tx_tail;     /* written by ISR  */
static uint32_t          s_tx_dropped;  /* main only       */

bool comms_uart_init(uint32_t baud)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();

    GPIO_InitTypeDef g = {0};
    g.Pin   = GPIO_PIN_9;               /* TX */
    g.Mode  = GPIO_MODE_AF_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin   = GPIO_PIN_10;              /* RX */
    g.Mode  = GPIO_MODE_INPUT;
    g.Pull  = GPIO_PULLUP;              /* idle-high when the adapter is unplugged */
    HAL_GPIO_Init(GPIOA, &g);

    s_huart.Instance          = USART1;
    s_huart.Init.BaudRate     = baud;
    s_huart.Init.WordLength   = UART_WORDLENGTH_8B;
    s_huart.Init.StopBits     = UART_STOPBITS_1;
    s_huart.Init.Parity       = UART_PARITY_NONE;
    s_huart.Init.Mode         = UART_MODE_TX_RX;
    s_huart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    s_huart.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&s_huart) != HAL_OK) {
        return false;
    }

    s_rx_head = s_rx_tail = 0u;
    s_tx_head = s_tx_tail = 0u;

    /* Priority 1: above SysTick (TICK_INT_PRIORITY = 15), so a received byte is
     * never delayed behind the tick handler. Both handlers are only a few cycles long. */
    HAL_NVIC_SetPriority(USART1_IRQn, 1u, 0u);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    USART1->CR1 |= USART_CR1_RXNEIE;    /* main context, ISR not yet active for TX */
    return true;
}

/* ------------------------------------------------------------------ ISR (keep short) */

void comms_uart_irq_handler(void)
{
    const uint32_t sr = USART1->SR;

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE)) != 0u) {
        /* Reading SR then DR clears RXNE and the error flags. */
        const uint8_t byte = (uint8_t)(USART1->DR & 0xFFu);
        if ((sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE)) != 0u) {
            s_rx_errors++;
        }
        if (((sr & USART_SR_RXNE) != 0u) && ((sr & (USART_SR_FE | USART_SR_NE)) == 0u)) {
            const uint16_t next = (uint16_t)((s_rx_head + 1u) & RX_MASK);
            if (next != s_rx_tail) {
                s_rx_buf[s_rx_head] = byte;
                s_rx_head = next;           /* publish after the data is stored */
            } else {
                s_rx_dropped++;             /* main loop too slow: drop, never block */
            }
        }
    }

    if (((USART1->CR1 & USART_CR1_TXEIE) != 0u) && ((sr & USART_SR_TXE) != 0u)) {
        if (s_tx_tail != s_tx_head) {
            USART1->DR = s_tx_buf[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1u) & TX_MASK);
        } else {
            USART1->CR1 &= ~USART_CR1_TXEIE; /* nothing left: stop TXE interrupts */
        }
    }
}

/* ------------------------------------------------------------------ main-loop side */

uint32_t comms_uart_read(uint8_t *dst, uint32_t max)
{
    uint32_t n = 0u;
    uint16_t tail = s_rx_tail;
    while ((n < max) && (tail != s_rx_head)) {
        dst[n++] = s_rx_buf[tail];
        tail = (uint16_t)((tail + 1u) & RX_MASK);
    }
    s_rx_tail = tail;                       /* free the slots in one store */
    return n;
}

void comms_uart_write(const char *s)
{
    if (s == NULL) {
        return;
    }
    const uint32_t len = (uint32_t)strlen(s);
    const uint16_t head = s_tx_head;
    const uint32_t used = (uint32_t)((head - s_tx_tail) & TX_MASK);
    const uint32_t free_slots = (COMMS_TX_BUF_SIZE - 1u) - used;
    if (len > free_slots) {
        s_tx_dropped++;                     /* all-or-nothing: never send half a line */
        return;
    }

    uint16_t h = head;
    for (uint32_t i = 0u; i < len; i++) {
        s_tx_buf[h] = (uint8_t)s[i];
        h = (uint16_t)((h + 1u) & TX_MASK);
    }
    s_tx_head = h;                          /* publish after the data is stored */

    /* CR1 is also modified by the ISR: do the read-modify-write with IRQs masked. */
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    USART1->CR1 |= USART_CR1_TXEIE;
    __set_PRIMASK(primask);
}

uint32_t comms_uart_rx_dropped(void) { return s_rx_dropped; }
uint32_t comms_uart_tx_dropped(void) { return s_tx_dropped; }
uint32_t comms_uart_rx_errors(void)  { return s_rx_errors; }
