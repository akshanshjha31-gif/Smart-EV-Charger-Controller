/**
 * @file    comms_uart.h
 * @brief   Interrupt-driven USART1 with fixed-size RX and TX ring buffers (FR-03.7).
 *
 * Pins: PA9 = TX, PA10 = RX. 115200 8N1.
 *
 * Concurrency model (single core, two contexts: main loop and USART1 ISR):
 *   - Each ring is single-producer / single-consumer. Every index is written by exactly
 *     one context: RX head by the ISR, RX tail by main; TX head by main, TX tail by ISR.
 *   - Indices are 16-bit, so their loads and stores are single, atomic instructions on
 *     Cortex-M3. They are volatile so the compiler re-reads them every time.
 *   - The buffers are volatile, so a data byte is stored before the index that
 *     publishes it.
 *   - USART1->CR1 is read-modify-written by both contexts (TXEIE). Main does its update
 *     with interrupts masked (PRIMASK) so the ISR cannot interleave.
 * Overflow policy: RX bytes that do not fit are dropped and counted. TX writes are
 * all-or-nothing: text that does not fit is dropped whole and counted (never blocks).
 */
#ifndef COMMS_UART_H
#define COMMS_UART_H

#include <stdbool.h>
#include <stdint.h>

#define COMMS_RX_BUF_SIZE 128u   /* must be a power of two */
#define COMMS_TX_BUF_SIZE 1024u  /* must be a power of two; > longest report (FAULTS) */

bool     comms_uart_init(uint32_t baud);

/** Copy up to @p max received bytes into @p dst. Non-blocking. @return bytes copied. */
uint32_t comms_uart_read(uint8_t *dst, uint32_t max);

/** Queue a NUL-terminated string for transmission. Non-blocking. */
void     comms_uart_write(const char *s);

/** Called from USART1_IRQHandler. */
void     comms_uart_irq_handler(void);

uint32_t comms_uart_rx_dropped(void);
uint32_t comms_uart_tx_dropped(void);
uint32_t comms_uart_rx_errors(void);

#endif /* COMMS_UART_H */
