/* Buoc 6: W25Q64 (VCC 3.3V, GND, CS A4, CLK A5, DO A6, DI A7, WP/HOLD len 3.3V).
 * Doc JEDEC ID, xoa sector cuoi, ghi 256 byte mau roi doc lai so sanh.
 * Dat khi: ID EF4017 (W25Q64), "GHI/DOC OK". Sector cuoi la noi firmware chinh
 * luu nguong -> sau bai test nguong ve mac dinh, khong sao.
 * Nap: make hw-flash T=b6_flash ; xem ket qua: picocom -b 115200 /dev/ttyUSB0 */
#include "hw_common.h"              /* hw_log (in ra UART), hw_sleep */
#include "hal_spi.h"
#include "w25q.h"

void test_main(void)
{
    static uint8_t wr[256], rd[256];                     /* wr: du lieu ghi, rd: du lieu doc lai (static de khong ton stack) */
    hal_spi_init();                                      /* Bat SPI1 o toc do cham */
    for (;;) {
        if (w25q_init() != HAL_OK) {                     /* Khong nhan duoc chip */
            hw_log("Flash LOI: ID %06lX", (unsigned long)w25q_jedec_id());
            hw_log("000000/FFFFFF = mat day/nguon");     /* Goi y: 000000 hoac FFFFFF la day loi hoac mat nguon */
            hw_sleep(2000);                              /* Thu lai sau 2 s */
            continue;
        }
        uint32_t cap = w25q_capacity(), addr = cap - W25Q_SECTOR_SIZE;   /* addr = dau sector cuoi */
        hw_log("ID %06lX, %lu KB", (unsigned long)w25q_jedec_id(), (unsigned long)(cap / 1024));
        for (int i = 0; i < 256; i++) wr[i] = (uint8_t)(i * 7 + 3);      /* Tao 256 byte mau de nhan ra loi */
        bool ok = w25q_erase_sector(addr) == HAL_OK &&                   /* Xoa sector cuoi */
                  w25q_write_page(addr, wr, sizeof wr) == HAL_OK &&      /* Ghi 1 page */
                  w25q_read(addr, rd, sizeof rd) == HAL_OK;              /* Doc lai */
        int bad = 0;
        for (int i = 0; ok && i < 256; i++) bad += rd[i] != wr[i];      /* Dem so byte doc lai bi sai */
        if (ok && !bad) hw_log("GHI/DOC OK");
        else            hw_log("GHI/DOC LOI (%d byte sai)", bad);
        hw_sleep(5000);                                  /* Lap lai moi 5 s */
    }
}
