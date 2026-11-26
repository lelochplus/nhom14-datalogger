/*
 * hal_spi - SPI1 master mode 0 + chan CS (Dev 2: feature/hal-i2c-spi)
 * Chi task_comm dung SPI (Flash W25Q64) nen khong can mutex.
 * ponytail: them mutex khi co thiet bi SPI thu hai o task khac.
 * Chan: PA5 = SCK (clock), PA6 = MISO (chip -> STM32), PA7 = MOSI (STM32 -> chip), PA4 = CS.
 */
#ifndef HAL_SPI_H                   /* Chong include 2 lan */
#define HAL_SPI_H

#include "hal_common.h"             /* bool, uint8_t, size_t */

void    hal_spi_init(void);                 /* mac dinh toc do cham */
void    hal_spi_set_fast(bool fast);        /* cham ~281 kHz / nhanh 18 MHz */
void    hal_spi_cs(bool active);            /* active = keo CS xuong 0 (bat dau 1 lenh voi chip) */
uint8_t hal_spi_xfer(uint8_t tx);           /* Gui 1 byte va dong thoi nhan ve 1 byte */
/* Truyen/nhan khoi: tx == NULL -> gui 0xFF, rx == NULL -> bo du lieu nhan */
void    hal_spi_xfer_buf(const uint8_t *tx, uint8_t *rx, size_t len);

#endif /* HAL_SPI_H */
