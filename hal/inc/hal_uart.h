/*
 * hal_uart - USART1 (Dev 1: feature/hal-gpio-uart)
 * TX: thread-safe bang mutex. RX: ngat -> stream buffer (xStreamBufferSendFromISR).
 * Chan: PA9 = TX (gui), PA10 = RX (nhan), toc do 115200 baud, 8 bit, khong parity, 1 stop.
 */
#ifndef HAL_UART_H                  /* Chong include 2 lan */
#define HAL_UART_H

#include "hal_common.h"             /* hal_status_t: HAL_OK / HAL_BUSY / HAL_TIMEOUT ... */
#include "FreeRTOS.h"               /* TickType_t cho tham so timeout */

void hal_uart_init(uint32_t baud);  /* Goi 1 lan trong main() TRUOC khi tao task: tao mutex + stream buffer, cau hinh USART1 */

/* Gui len byte. Tra HAL_BUSY neu task khac giu UART qua timeout. */
hal_status_t hal_uart_write(const void *data, size_t len, TickType_t timeout);
hal_status_t hal_uart_puts(const char *s, TickType_t timeout);     /* Gui chuoi ket thuc bang '\0' */

/* Doc toi da len byte da nhan, cho toi da timeout. Tra so byte doc duoc. */
size_t hal_uart_read(void *buf, size_t len, TickType_t timeout);   /* timeout = 0: co gi lay nay, khong cho */

#endif /* HAL_UART_H */
