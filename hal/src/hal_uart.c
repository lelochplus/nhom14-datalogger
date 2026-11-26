#include <string.h>                 /* strlen() cho hal_uart_puts */
#include "hal_uart.h"
#include "hal_gpio.h"               /* hal_gpio_config() de dat che do chan PA9/PA10 */
#include "bsp.h"                    /* BSP_UART_PORT, BSP_UART_TX_PIN, BSP_UART_RX_PIN, BSP_IRQ_PRIO */
#include "task.h"                   /* xTaskGetTickCount() de do timeout khi gui */
#include "semphr.h"                 /* Mutex bao ve duong TX */
#include "stream_buffer.h"          /* Ong dem byte giua ngat RX va task */

#define RX_BUF_SIZE 128             /* Ong dem nhan 128 byte: du cho vai dong lenh go tu PC */

static SemaphoreHandle_t s_tx_mutex;        /* Mutex: moi lan chi 1 task duoc gui, cac dong khong tron chu */
static StreamBufferHandle_t s_rx_stream;    /* Ngat do byte vao, task_comm lay ra */

void hal_uart_init(uint32_t baud)
{
    s_tx_mutex  = xSemaphoreCreateMutex();              /* Tao mutex cho TX */
    s_rx_stream = xStreamBufferCreate(RX_BUF_SIZE, 1);  /* Tao ong dem RX, co 1 byte la danh thuc task doc */
    configASSERT(s_tx_mutex && s_rx_stream);            /* Het heap thi dung lai ngay de de tim loi */

    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;               /* Bat clock cho USART1 (nam tren bus APB2) */
    hal_gpio_config(BSP_UART_PORT, BSP_UART_TX_PIN, HAL_GPIO_AF_PP);       /* PA9 = TX: AF push-pull, khoi USART tu dieu khien */
    hal_gpio_config(BSP_UART_PORT, BSP_UART_RX_PIN, HAL_GPIO_IN_PULLUP);   /* PA10 = RX: dau vao co keo len (ranh = muc 1) */

    /* USART1 tren APB2 chay 72 MHz: 72 000 000 / 115200 = 625. Cong baud/2 de lam tron thay vi cat */
    USART1->BRR = (SystemCoreClock + baud / 2u) / baud;
    /* TE: cho gui, RE: cho nhan, RXNEIE: ngat khi nhan 1 byte, UE: bat USART */
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE;

    NVIC_SetPriority(USART1_IRQn, BSP_IRQ_PRIO);           /* Uu tien 6 (>= 5) de duoc goi API ...FromISR trong ngat */
    NVIC_EnableIRQ(USART1_IRQn);                           /* Cho phep ngat USART1 trong NVIC */
}

hal_status_t hal_uart_write(const void *data, size_t len, TickType_t timeout)
{
    const uint8_t *p = data;                               /* Doc du lieu theo tung byte */

    if (xSemaphoreTake(s_tx_mutex, timeout) != pdTRUE)     /* Lay mutex; task khac dang gui qua lau thi bo */
        return HAL_BUSY;

    /* ponytail: TX polling (~87 us/byte @115200) chan CPU trong luc gui;
     * chuyen sang DMA1 Channel4 neu dong log dai lam tre task khac.
     * 1 byte tren day = 1 start + 8 data + 1 stop = 10 bit -> 10 / 115200 = 87 us */
    TickType_t start = xTaskGetTickCount();                /* Moc thoi gian de tinh timeout */
    hal_status_t st = HAL_OK;
    for (size_t i = 0; i < len && st == HAL_OK; i++) {     /* Gui lan luot tung byte */
        while (!(USART1->SR & USART_SR_TXE))               /* Cho co TXE = 1: thanh ghi gui da trong */
            if (xTaskGetTickCount() - start > timeout) { st = HAL_TIMEOUT; break; }   /* Cho qua lau thi bao loi */
        if (st == HAL_OK) USART1->DR = p[i];               /* Ghi byte vao DR, phan cung tu day ra chan TX */
    }

    xSemaphoreGive(s_tx_mutex);                            /* Tra mutex cho task khac */
    return st;
}

hal_status_t hal_uart_puts(const char *s, TickType_t timeout)
{
    return hal_uart_write(s, strlen(s), timeout);          /* Do do dai chuoi roi gui */
}

size_t hal_uart_read(void *buf, size_t len, TickType_t timeout)
{
    return xStreamBufferReceive(s_rx_stream, buf, len, timeout);   /* Lay toi da len byte tu ong dem, tra so byte lay duoc */
}

void USART1_IRQHandler(void)                               /* Ngat USART1: chay moi khi nhan duoc 1 byte */
{
    BaseType_t woken = pdFALSE;                            /* Co task uu tien cao hon vua duoc danh thuc khong */
    uint32_t sr = USART1->SR;                              /* Doc thanh ghi trang thai 1 lan */

    if (sr & (USART_SR_RXNE | USART_SR_ORE)) {             /* RXNE: co byte moi; ORE: tran (byte cu chua lay da co byte moi) */
        uint8_t c = (uint8_t)USART1->DR;   /* Doc DR: lay byte, dong thoi xoa co RXNE va ORE (doc SR roi doc DR) */
        if (sr & USART_SR_RXNE)            /* Chi cat byte khi that su co byte moi */
            xStreamBufferSendFromISR(s_rx_stream, &c, 1, &woken);   /* Dua byte vao ong dem; ong day thi byte bi bo */
    }
    portYIELD_FROM_ISR(woken);                             /* Neu co task uu tien cao hon vua thuc thi chuyen sang ngay */
}
