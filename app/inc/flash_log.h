/*
 * flash_log - log vong + luu cau hinh tren Flash W25Q64 (Dev 3).
 *
 * Bo tri chip: sector 0 .. N-1 la log vong (ban ghi 16 byte), sector cuoi luu cau hinh.
 * W25Q64 = 2048 sector: sector 0..2046 cho log (524 032 ban ghi), sector 2047 (0x7FF000) cho cau hinh.
 * Moi ham tu khoa mutex nen task_comm (ghi, xuat log) va task_display (xem lich su,
 * ve bieu do) dung chung duoc. Chi goi sau khi scheduler chay, tru fl_os_init().
 *
 * Dia chi tra ve la dia chi tuyet doi tren chip: con tro doc khong bi lech khi log
 * quay vong giua chung (ban ghi da bi xoa de thi fl_read_at tra false, bo qua).
 */
#ifndef FLASH_LOG_H                /* Chong include 2 lan */
#define FLASH_LOG_H

#include "app_logic.h"             /* app_sample_t, app_config_t, APP_REC_SIZE */

bool     fl_os_init(void);                 /* tao mutex, goi 1 lan trong main() */
bool     fl_mount(void);                   /* nhan chip, tim cho ghi; false neu khong thay chip */
bool     fl_ready(void);                   /* true: Flash dang dung duoc */

bool     fl_append(const app_sample_t *s); /* false: loi ghi -> da tu unmount */
uint32_t fl_count(void);                   /* so ban ghi dang luu */
uint32_t fl_capacity(void);                /* so ban ghi toi da cua vung log */
uint32_t fl_jedec_id(void);                /* ID chip, de in ra terminal */

/* Duyet log: ban ghi thu n tinh nguoc tu moi nhat (n = 1 la moi nhat, n >= count la cu nhat) */
uint32_t fl_addr_back(uint32_t n);
uint32_t fl_addr_next(uint32_t addr);      /* Dia chi ban ghi ngay sau addr (co quay vong) */
uint32_t fl_head(void);                    /* dia chi se ghi ban ghi ke tiep (= diem dung) */
bool     fl_read_at(uint32_t addr, app_sample_t *s);    /* Doc + kiem CRC 1 ban ghi; false neu trong/hong */
bool     fl_read_newest(uint32_t k, app_sample_t *s);   /* k = 0 la moi nhat */

bool     fl_erase_all(void);               /* xoa chip, mat ca cau hinh; 20..100 s */
bool     fl_cfg_load(app_config_t *c);     /* Doc nguong da luu o sector cuoi */
bool     fl_cfg_save(const app_config_t *c);   /* Xoa sector cuoi roi ghi nguong moi */

#endif /* FLASH_LOG_H */
