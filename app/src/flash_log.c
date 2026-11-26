#include <string.h>                 /* memcmp de so ban ghi vua ghi */
#include "flash_log.h"
#include "w25q.h"                   /* Driver chip Flash */
#include "FreeRTOS.h"
#include "semphr.h"                 /* Mutex: task_comm ghi, task_display doc cung luc */

#define SECTOR    W25Q_SECTOR_SIZE          /* 4096 byte */
#define REC       APP_REC_SIZE              /* 16 byte moi ban ghi -> 256 ban ghi / sector */
#define LOCK_WAIT pdMS_TO_TICKS(2000)     /* xoa sector lau nhat 400 ms */

static SemaphoreHandle_t s_mutex;       /* Khoa chung cho moi lan dung chip */
static bool     s_ready;                /* true: da nhan chip, dang dung duoc */
static uint32_t s_log_size;              /* byte vung log = (so sector - 1) * SECTOR */
static uint32_t s_cfg_addr;              /* sector cuoi */
static uint32_t s_head;                  /* cho ghi ke tiep */
static uint32_t s_oldest;                /* ban ghi cu nhat */

static bool lock(void)    { return xSemaphoreTake(s_mutex, LOCK_WAIT) == pdTRUE; }   /* Lay khoa, cho toi da 2 s */
static void unlock(void)  { xSemaphoreGive(s_mutex); }                               /* Tra khoa */

static bool rec_erased(uint32_t addr)    /* O tai addr con trong khong? */
{
    uint8_t b = 0;
    w25q_read(addr, &b, 1);              /* Chi doc byte dau cua ban ghi */
    return b == 0xFF;                    /* 0xFF = chua ghi (ban ghi that luon bat dau bang 0xA5) */
}

/* Xoa sector neu con du lieu; neu do la sector chua ban ghi cu nhat thi doi moc cu nhat */
static bool erase_if_used(uint32_t addr)
{
    if (rec_erased(addr)) return true;                          /* Da trong san: bo qua, do mat ~45 ms */
    if (w25q_erase_sector(addr) != HAL_OK) return false;        /* Xoa that */
    if (s_oldest / SECTOR == addr / SECTOR) s_oldest = (addr + SECTOR) % s_log_size;   /* Vua xoa phan cu nhat -> cu nhat dich sang sector sau */
    return true;
}

bool fl_os_init(void)
{
    s_mutex = xSemaphoreCreateMutex();   /* Tao mutex (goi trong main truoc khi chay scheduler) */
    return s_mutex != NULL;              /* false = het heap */
}

bool fl_mount(void)
{
    if (!lock()) return false;
    s_ready = false;
    if (w25q_init() == HAL_OK && w25q_capacity() >= 4 * SECTOR) {      /* Nhan duoc chip va chip du lon */
        uint32_t n = w25q_capacity() / SECTOR - 1;                     /* So sector cho log: 2048 - 1 = 2047 */
        s_log_size = n * SECTOR;                                       /* Kich thuoc vung log (byte) */
        s_cfg_addr = s_log_size;                                       /* Sector cau hinh nam ngay sau vung log */
        s_head     = app_log_find_head(SECTOR, n, rec_erased);         /* Do tim cho ghi tiep (sau khi mat dien) */
        s_oldest   = app_log_find_oldest(s_head, SECTOR, n, rec_erased);   /* Tim ban ghi cu nhat */
        s_ready    = true;
    }
    unlock();
    return s_ready;
}

bool fl_ready(void) { return s_ready; }

bool fl_append(const app_sample_t *s)
{
    uint8_t rec[REC], back[REC];             /* rec: ban ghi se ghi; back: doc lai de so */
    app_rec_pack(s, rec);                    /* Dong goi mau thanh 16 byte (khong can khoa vi chua dung chip) */

    if (!s_ready || !lock()) return false;
    bool ok = true;
    if (s_head % SECTOR == 0) {                               /* sang sector moi */
        /* Xoa sector nay VA sector ke tiep: luon giu 1 sector trong ngay sau cho dang ghi.
         * Sau khi mat dien, app_log_find_head tim cho "da ghi -> trong" duy nhat do. */
        ok = erase_if_used(s_head) && erase_if_used((s_head + SECTOR) % s_log_size);
    }
    ok = ok && w25q_write_page(s_head, rec, REC) == HAL_OK;   /* Ghi 16 byte */
    ok = ok && w25q_read(s_head, back, REC) == HAL_OK && memcmp(rec, back, REC) == 0;   /* Doc lai, so tung byte */
    if (ok) s_head = (s_head + REC) % s_log_size;             /* Dung: tien 16 byte, het vung log thi quay ve 0 */
    else    s_ready = false;                                  /* task_comm se mount lai */
    unlock();
    return ok;
}

/* So ban ghi = khoang cach oldest -> head. Cong s_log_size truoc khi lay du de dung ca khi head da quay ve dau */
uint32_t fl_count(void)    { return s_ready ? ((s_head + s_log_size - s_oldest) % s_log_size) / REC : 0; }
uint32_t fl_capacity(void) { return s_log_size / REC; }          /* 2047 * 4096 / 16 = 524 032 ban ghi */
uint32_t fl_jedec_id(void) { return w25q_jedec_id(); }
uint32_t fl_head(void)     { return s_head; }

uint32_t fl_addr_back(uint32_t n)
{
    uint32_t c = fl_count();
    if (n > c) n = c;                                        /* Lui qua so ban ghi dang co thi dung o ban ghi cu nhat */
    return (s_head + s_log_size - n * REC) % s_log_size;     /* Lui n ban ghi tu head, co quay vong */
}

uint32_t fl_addr_next(uint32_t addr) { return (addr + REC) % s_log_size; }   /* Ban ghi ke tiep, het vung thi ve 0 */

bool fl_read_at(uint32_t addr, app_sample_t *s)
{
    uint8_t rec[REC];
    if (!s_ready || !lock()) return false;
    bool ok = w25q_read(addr, rec, REC) == HAL_OK;          /* Doc 16 byte */
    unlock();
    return ok && app_rec_unpack(rec, s);                     /* Mo goi + kiem dau 0xA5 va CRC */
}

bool fl_read_newest(uint32_t k, app_sample_t *s)
{
    if (k >= fl_count()) return false;                       /* Khong co ban ghi thu k */
    return fl_read_at(fl_addr_back(k + 1), s);               /* k = 0 -> lui 1 ban ghi = moi nhat */
}

bool fl_erase_all(void)
{
    if (!lock()) return false;
    bool ok = w25q_erase_chip() == HAL_OK;                   /* Xoa ca chip, 20..100 s */
    s_head = s_oldest = 0;                                   /* Log bat dau lai tu dau */
    s_ready = ok;
    unlock();
    return ok;
}

bool fl_cfg_load(app_config_t *c)
{
    uint8_t rec[REC];
    if (!s_ready || !lock()) return false;
    bool ok = w25q_read(s_cfg_addr, rec, REC) == HAL_OK;    /* Doc 16 byte o sector cuoi */
    unlock();
    return ok && app_cfg_unpack(rec, c);                     /* Kiem dau 0xC5, CRC va gioi han; sai thi giu mac dinh */
}

/* ponytail: xoa + ghi 1 sector moi lan luu (chiu ~100 000 lan, qua du khi chinh tay).
 * Mat dien dung luc luu thi lan khoi dong sau dung nguong mac dinh. */
bool fl_cfg_save(const app_config_t *c)
{
    uint8_t rec[REC];
    app_cfg_pack(c, rec);                                    /* Dong goi cau hinh thanh 16 byte */
    if (!s_ready || !lock()) return false;
    bool ok = w25q_erase_sector(s_cfg_addr) == HAL_OK &&     /* Xoa sector cau hinh */
              w25q_write_page(s_cfg_addr, rec, REC) == HAL_OK;   /* Ghi ban moi */
    unlock();
    return ok;
}
