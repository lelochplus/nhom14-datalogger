#include "hal_spi.h"
#include "hal_gpio.h"               /* hal_gpio_config / hal_gpio_write cho chan SPI va CS */
#include "bsp.h"                    /* BSP_SPI_PORT, BSP_SPI_*_PIN, BSP_FLASH_CS_* */

/* SPI1 nam tren APB2 = 72 MHz. Truong BR (3 bit) trong CR1 chon so chia: 0 -> /2, 1 -> /4, ..., 7 -> /256 */
#define SPI_BR_SLOW (7u << SPI_CR1_BR_Pos)   /* 72 MHz / 256 = 281 kHz: dung luc moi khoi dong */
#define SPI_BR_FAST (1u << SPI_CR1_BR_Pos)   /* 72 MHz / 4   = 18 MHz: dung sau khi nhan duoc chip */

void hal_spi_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;                                    /* Bat clock cho SPI1 */
    hal_gpio_config(BSP_SPI_PORT, BSP_SPI_SCK_PIN,  HAL_GPIO_AF_PP);       /* PA5 SCK: AF push-pull, khoi SPI tu phat clock */
    hal_gpio_config(BSP_SPI_PORT, BSP_SPI_MOSI_PIN, HAL_GPIO_AF_PP);       /* PA7 MOSI: AF push-pull, du lieu STM32 -> chip */
    hal_gpio_config(BSP_SPI_PORT, BSP_SPI_MISO_PIN, HAL_GPIO_IN_PULLUP);   /* PA6 MISO: dau vao, khong co chip thi doc ra 0xFF */
    hal_gpio_write(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, 1);                /* Ghi CS = 1 TRUOC (khong chon chip)... */
    hal_gpio_config(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, HAL_GPIO_OUT_PP); /* ...roi moi bien chan thanh dau ra, tranh CS xuong 0 thoang qua */

    /* Master, mode 0, MSB first, NSS phan mem */
    /* MSTR: STM32 la chu. SSM|SSI: khong dung chan NSS, tu bao "toi la chu".
     * Khong bat CPOL/CPHA -> mode 0: clock nghi o muc 0, lay mau o canh len. SPE: bat SPI */
    SPI1->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_BR_SLOW | SPI_CR1_SPE;
}

void hal_spi_set_fast(bool fast)
{
    while (SPI1->SR & SPI_SR_BSY) {}                       /* Cho SPI truyen xong byte dang do */
    SPI1->CR1 &= ~SPI_CR1_SPE;                             /* Tat SPI truoc khi doi toc do */
    SPI1->CR1 = (SPI1->CR1 & ~SPI_CR1_BR) | (fast ? SPI_BR_FAST : SPI_BR_SLOW);   /* Xoa 3 bit BR roi ghi so chia moi */
    SPI1->CR1 |= SPI_CR1_SPE;                              /* Bat lai SPI */
}

void hal_spi_cs(bool active)
{
    hal_gpio_write(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, !active);   /* CS tich cuc muc thap: active = true -> ghi 0 */
}

uint8_t hal_spi_xfer(uint8_t tx)
{
    /* SPI master luon tu hoan tat sau 8 xung clock nen khong can timeout */
    while (!(SPI1->SR & SPI_SR_TXE)) {}                    /* Cho thanh ghi gui trong */
    *(volatile uint8_t *)&SPI1->DR = tx;                   /* Ghi dung 8 bit vao DR -> phan cung phat 8 xung clock */
    while (!(SPI1->SR & SPI_SR_RXNE)) {}                   /* Cho 8 bit cua chip ve du */
    return *(volatile uint8_t *)&SPI1->DR;                 /* Doc byte nhan duoc (doc DR cung xoa co RXNE) */
}

void hal_spi_xfer_buf(const uint8_t *tx, uint8_t *rx, size_t len)
{
    for (size_t i = 0; i < len; i++) {                     /* Doi lan luot tung byte */
        uint8_t r = hal_spi_xfer(tx ? tx[i] : 0xFF);       /* Khong co gi de gui (chi doc) thi gui 0xFF de co clock */
        if (rx) rx[i] = r;                                 /* Khong can du lieu nhan (chi ghi) thi bo qua */
    }
}
