/* w25q - SPI NOR Flash Winbond W25Q64 (W25Q32/128 cung chay) tren SPI1
 * (Dev 3: feature/task-comm). Chi goi tu task_comm (sau khi scheduler chay).
 * Flash NOR: chi ghi duoc bit 1 -> 0. Muon co lai bit 1 phai xoa ca sector 4 KB (xoa xong = 0xFF). */
#ifndef W25Q_H                      /* Chong include 2 lan */
#define W25Q_H

#include "hal_common.h"             /* hal_status_t, uint32_t, size_t */

#define W25Q_PAGE_SIZE    256u      /* Don vi ghi 1 lan (Page Program) */
#define W25Q_SECTOR_SIZE  4096u     /* Don vi xoa nho nhat (Sector Erase) */

/* Doc JEDEC ID; tra HAL_ERROR neu khong thay chip Winbond */
hal_status_t w25q_init(void);
uint32_t     w25q_capacity(void);   /* byte, theo JEDEC ID (W25Q64: 8 MB) */
uint32_t     w25q_jedec_id(void);   /* 3 byte ID ghep lai, W25Q64 = 0xEF4017 */

hal_status_t w25q_read(uint32_t addr, uint8_t *buf, size_t len);         /* Doc len byte bat dau tu addr */
/* Ghi toi da toi het page chua addr (vung dich phai da xoa) */
hal_status_t w25q_write_page(uint32_t addr, const uint8_t *buf, size_t len);
hal_status_t w25q_erase_sector(uint32_t addr);   /* 4 KB, ~45 ms (max 400 ms) */
hal_status_t w25q_erase_chip(void);              /* W25Q64 ~20 s (max 100 s) */

#endif
