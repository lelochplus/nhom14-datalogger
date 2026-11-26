#include "w25q.h"
#include "hal_spi.h"                /* Moi thao tac voi chip deu di qua SPI */
#include "FreeRTOS.h"
#include "task.h"                   /* vTaskDelay, xTaskGetTickCount khi cho chip */

/* Ma lenh cua chip W25Q (lay tu datasheet Winbond) */
#define CMD_WRITE_ENABLE   0x06     /* Mo khoa ghi: bat buoc truoc moi lan ghi hoac xoa */
#define CMD_READ_STATUS1   0x05     /* Doc thanh ghi trang thai 1 */
#define CMD_READ_DATA      0x03     /* Doc lien tiep tu 1 dia chi */
#define CMD_PAGE_PROGRAM   0x02     /* Ghi toi da 256 byte trong 1 page */
#define CMD_SECTOR_ERASE   0x20     /* Xoa 1 sector 4 KB */
#define CMD_CHIP_ERASE     0xC7     /* Xoa ca chip */
#define CMD_RELEASE_PD     0xAB     /* Danh thuc chip neu dang ngu (power-down) */
#define CMD_JEDEC_ID       0x9F     /* Doc 3 byte nhan dang chip */
#define STATUS_BUSY        0x01     /* Bit 0 thanh ghi trang thai: 1 = chip dang ban ghi/xoa */

static uint32_t s_jedec;            /* JEDEC ID doc duoc luc init */

static void cmd_addr(uint8_t cmd, uint32_t addr)   /* Gui 1 byte lenh + 3 byte dia chi (CS do ham goi lo) */
{
    uint8_t f[4] = { cmd, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr };   /* Dia chi 24 bit, byte cao truoc */
    hal_spi_xfer_buf(f, NULL, sizeof f);           /* Chi gui, bo du lieu nhan ve */
}

static void cmd_only(uint8_t cmd)                  /* Lenh 1 byte, khong dia chi (vd 0x06) */
{
    hal_spi_cs(true);                              /* CS xuong 0: bat dau lenh */
    hal_spi_xfer(cmd);
    hal_spi_cs(false);                             /* CS len 1: ket thuc lenh, chip moi thi hanh */
}

/* Cho het BUSY. Thao tac lau (xoa) thi nhuong CPU cho task khac giua cac lan hoi. */
static hal_status_t wait_ready(uint32_t timeout_ms)
{
    TickType_t t0 = xTaskGetTickCount();           /* Moc bat dau cho */
    for (;;) {
        hal_spi_cs(true);
        hal_spi_xfer(CMD_READ_STATUS1);            /* Hoi trang thai */
        uint8_t st = hal_spi_xfer(0xFF);           /* Gui byte rong de nhan ve 1 byte trang thai */
        hal_spi_cs(false);
        if (!(st & STATUS_BUSY)) return HAL_OK;    /* Bit BUSY = 0: chip ranh */
        if (xTaskGetTickCount() - t0 > pdMS_TO_TICKS(timeout_ms)) return HAL_TIMEOUT;   /* Cho qua lau */
        if (timeout_ms > 10) vTaskDelay(1);        /* Viec lau (xoa) thi ngu 1 ms giua 2 lan hoi; ghi page (3 ms) thi hoi lien */
    }
}

hal_status_t w25q_init(void)
{
    hal_spi_set_fast(true);           /* W25Q chiu toi 50 MHz voi lenh 0x03 */
    cmd_only(CMD_RELEASE_PD);         /* phong khi chip dang power-down */
    vTaskDelay(pdMS_TO_TICKS(1));     /* tRES1 3 us */

    uint8_t id[3];
    hal_spi_cs(true);
    hal_spi_xfer(CMD_JEDEC_ID);                    /* Hoi ID */
    hal_spi_xfer_buf(NULL, id, sizeof id);         /* Doc 3 byte: hang, loai, dung luong */
    hal_spi_cs(false);
    s_jedec = ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | id[2];   /* Ghep 3 byte thanh 1 so: EF 40 17 -> 0xEF4017 */

    /* EF = Winbond; id[2] = log2(dung luong): 0x16 4 MB, 0x17 8 MB, 0x18 16 MB */
    /* Khong cam chip thi doc ra FF FF FF -> bi tu choi */
    return (id[0] == 0xEF && id[2] >= 0x14 && id[2] <= 0x18) ? HAL_OK : HAL_ERROR;
}

uint32_t w25q_capacity(void) { return 1UL << (s_jedec & 0xFF); }   /* 1 << 0x17 = 2^23 = 8 388 608 byte */
uint32_t w25q_jedec_id(void) { return s_jedec; }

hal_status_t w25q_read(uint32_t addr, uint8_t *buf, size_t len)
{
    hal_spi_cs(true);
    cmd_addr(CMD_READ_DATA, addr);                 /* 0x03 + dia chi */
    hal_spi_xfer_buf(NULL, buf, len);              /* Doc lien tiep len byte, chip tu tang dia chi */
    hal_spi_cs(false);
    return HAL_OK;
}

hal_status_t w25q_write_page(uint32_t addr, const uint8_t *buf, size_t len)
{
    size_t room = W25Q_PAGE_SIZE - (addr % W25Q_PAGE_SIZE);   /* So byte con lai tu addr toi cuoi page */
    if (len == 0 || len > room) return HAL_ERROR;    /* vat qua page se ghi de dau page */

    cmd_only(CMD_WRITE_ENABLE);                      /* Mo khoa ghi */
    hal_spi_cs(true);
    cmd_addr(CMD_PAGE_PROGRAM, addr);                /* 0x02 + dia chi */
    hal_spi_xfer_buf(buf, NULL, len);                /* Gui du lieu can ghi */
    hal_spi_cs(false);                               /* CS len 1: chip bat dau ghi that */
    return wait_ready(5);                            /* tPP max 3 ms */
}

hal_status_t w25q_erase_sector(uint32_t addr)
{
    cmd_only(CMD_WRITE_ENABLE);                      /* Mo khoa */
    hal_spi_cs(true);
    cmd_addr(CMD_SECTOR_ERASE, addr);                /* 0x20 + dia chi bat ky trong sector can xoa */
    hal_spi_cs(false);                               /* Chip bat dau xoa (~45 ms) */
    return wait_ready(500);                          /* Cho toi da 500 ms */
}

hal_status_t w25q_erase_chip(void)
{
    cmd_only(CMD_WRITE_ENABLE);                      /* Mo khoa */
    cmd_only(CMD_CHIP_ERASE);                        /* Xoa ca chip */
    return wait_ready(200000);                       /* Cho toi da 200 s */
}
