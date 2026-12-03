#ifndef UART_AUDIO_H
#define UART_AUDIO_H

#include <stdint.h>
#include <stdbool.h>
#include "audio_activity.h"

/* Fallback demo path: real PCM from the Shure mic arrives framed over USART1
 * (PA9 TX / PA10 RX, 460800 8N1) from a laptop + UNO R3 USB-serial bridge.
 *
 * Frame format: 0x55 0xAA followed by 128 payload bytes = 64 little-endian
 * signed 16-bit mono samples (8 kHz effective sample rate). */

#define UART_AUDIO_BLOCK_SAMPLES 64u

extern volatile uint32_t uart_audio_byte_count;
extern volatile uint32_t uart_audio_block_count;
extern volatile uint32_t uart_audio_sync_fail_count;
extern volatile uint32_t uart_audio_overrun_count;
extern volatile uint32_t uart_audio_last_block_ms;

void uart_audio_init(void);
void uart_audio_task(audio_activity_t *activity);  /* call from the main loop */
bool uart_audio_active(uint32_t now_ms);           /* blocks arriving recently */
void uart_audio_irq_handler(void);                 /* called from USART1_IRQHandler */

/* Nonblocking binary TX (used by the serial audio streaming mode) */
uint32_t uart_audio_write_nb(const uint8_t *data, uint32_t len);  /* returns bytes accepted */

/* Binary audio-streaming mode, toggled by the host over UART RX:
 * 'S' = start streaming, 'Q' = stop. While enabled, ALL text output
 * (status printf, TinyUSB debug log) is suppressed so the byte stream
 * stays pure audio. */
void uart_audio_set_binary_mode(bool on);
bool uart_audio_binary_mode(void);

#endif
