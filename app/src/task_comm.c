/*
 * task_comm - ghi log vao Flash W25Q64, gui du lieu len PC qua UART, nhan lenh
 * cau hinh, xuat doan du lieu theo yeu cau (DUMP / LAST / LOG). Dev 3: feature/task-comm
 *
 * Xuat du lieu chay dan tung mau trong vong lap nen van ghi log binh thuong.
 * Khung xuat de may tinh (tools/datalogger.py) nhan biet:
 *   # BEGIN <lenh>
 *   time,temp_C,hum_pct,light_pct,flags
 *   ...cac dong CSV...
 *   # END <so dong>
 * Dong bat dau bang '#' la chu thich, chuong trinh tren may tinh bo qua duoc.
 */
#include <stdio.h>                  /* snprintf de tao chuoi in ra */
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "task_comm.h"
#include "app_ipc.h"                /* xLogQueue, xSysEvents, app_config_get/set, g_log_written/dropped */
#include "app_cfg.h"                /* TASK_COMM_PRIO, TASK_COMM_STACK, FLASH_RETRY_MS, EXPORT_CHUNK_RECORDS */
#include "hal_uart.h"
#include "hal_spi.h"
#include "ds3231.h"                 /* Dat gio RTC cho lenh TIME */
#include "flash_log.h"

#define UART_TIMEOUT pdMS_TO_TICKS(100)     /* Moi lan gui UART cho toi da 100 ms */

static TaskHandle_t xCommTaskHandle = NULL;
static TickType_t   s_flash_retry_at;       /* Thoi diem duoc phep thu nhan Flash lai */

/* Viec xuat du lieu dang chay */
static struct {
    bool     active, filter;        /* active: dang xuat; filter: co loc theo thoi gian (lenh LOG) */
    uint32_t cur, end;              /* dia chi tuyet doi tren Flash */
    uint32_t key_from, key_to;      /* loc theo thoi gian (LOG) */
    uint32_t sent;                  /* So dong da in, de in "# END <sent>" */
} s_exp;

static void say(const char *s) { hal_uart_puts(s, UART_TIMEOUT); }   /* Viet tat: in 1 chuoi ra UART */

/* ================= Flash ================= */

static void flash_try_mount(void)
{
    /* Flash dang dung duoc, hoac chua toi gio thu lai -> thoat.
     * (int32_t)(now - moc) < 0 nghia la "chua toi moc", van dung khi bo dem tick 32 bit tran ve 0 */
    if (fl_ready() || (int32_t)(xTaskGetTickCount() - s_flash_retry_at) < 0) return;

    if (!fl_mount()) {                                          /* Khong nhan duoc chip */
        xEventGroupClearBits(xSysEvents, EVT_FLASH_READY);      /* Bao task_display: Flash khong dung duoc */
        s_flash_retry_at = xTaskGetTickCount() + pdMS_TO_TICKS(FLASH_RETRY_MS);   /* Hen 5 s sau thu lai */
        say("# Flash: khong thay W25Q, thu lai sau\r\n");
        return;
    }
    char l[80];
    snprintf(l, sizeof l, "# Flash: ID %06lX, dang luu %lu/%lu mau\r\n",
             (unsigned long)fl_jedec_id(), (unsigned long)fl_count(), (unsigned long)fl_capacity());
    say(l);                                                     /* In ID chip va so mau dang luu */

    app_config_t cfg;                       /* nguong da luu tu lan truoc */
    if (fl_cfg_load(&cfg)) {                /* Co ban cau hinh hop le o sector cuoi */
        app_config_set(&cfg);               /* Dua vao cau hinh chung: task_sensor dung ngay */
        say("# Da nap nguong tu Flash\r\n");
    }
    xEventGroupSetBits(xSysEvents, EVT_FLASH_READY);            /* Bao task_display: Flash OK */
}

static void flash_append(const app_sample_t *s)
{
    flash_try_mount();                      /* Chua co Flash thi thu nhan lai (neu da toi gio) */
    if (!fl_ready()) return;
    if (fl_append(s)) {                     /* Ghi 1 ban ghi */
        g_log_written++;                    /* Dem so mau da ghi (lenh STAT in ra) */
    } else {
        say("# Flash: loi ghi, khoi dong lai Flash sau\r\n");
        xEventGroupClearBits(xSysEvents, EVT_FLASH_READY);
        s_flash_retry_at = xTaskGetTickCount() + pdMS_TO_TICKS(FLASH_RETRY_MS);   /* 5 s sau nhan lai chip */
    }
}

static void save_config(const app_config_t *cfg)
{
    app_config_set(cfg);                    /* Cac task thay ngay */
    if (!fl_cfg_save(cfg)) say("# Canh bao: chua luu duoc nguong vao Flash\r\n");   /* Luu de mat dien van con */
}

/* ================= Xuat du lieu ================= */

static void export_start(const char *what, uint32_t n_newest, const app_cmd_t *range)
{
    if (!fl_ready()) { say("ERR flash\r\n"); return; }
    s_exp.cur    = fl_addr_back(n_newest);  /* Bat dau: lui n ban ghi tu cho ghi (UINT32_MAX = tu ban ghi cu nhat) */
    s_exp.end    = fl_head();               /* Dung o cho ghi hien tai */
    s_exp.filter = range != NULL;           /* Lenh LOG thi co loc thoi gian */
    if (range) {
        s_exp.key_from = app_time_key(&range->time);       /* Doi moc dau thanh so de so sanh */
        s_exp.key_to   = app_time_key(&range->time_to);    /* Doi moc cuoi thanh so */
    }
    s_exp.sent   = 0;
    s_exp.active = true;                    /* Tu vong lap sau, export_step chay dan */
    say("# BEGIN ");
    say(what);
    say("\r\n" APP_CSV_HEADER);             /* Ket thuc dong BEGIN roi in dong tieu de CSV */
}

/* ponytail: LOG quet tuyen tinh ca vung log (~10 s khi day chip); tim nhi phan theo
 * thoi gian neu can nhanh hon, nhung phai xu ly truong hop tung chinh lui dong ho. */
static void export_step(void)
{
    char line[64];
    for (int i = 0; i < EXPORT_CHUNK_RECORDS && s_exp.cur != s_exp.end; i++) {   /* Moi lan goi toi da 32 ban ghi */
        app_sample_t s;
        bool ok = fl_read_at(s_exp.cur, &s);          /* trong/hong/da bi ghi de: bo qua */
        s_exp.cur = fl_addr_next(s_exp.cur);          /* Sang ban ghi ke tiep */
        if (!ok) continue;
        if (s_exp.filter) {                           /* Lenh LOG: chi lay mau trong khoang thoi gian */
            uint32_t k = app_time_key(&s.time);
            if (k < s_exp.key_from || k > s_exp.key_to) continue;
        }
        int len = app_format_csv(line, sizeof line, &s);   /* Tao dong CSV */
        if (len > 0 && len < (int)sizeof line) hal_uart_write(line, (size_t)len, UART_TIMEOUT);   /* Dong khong bi cat thi in */
        s_exp.sent++;
    }
    if (s_exp.cur == s_exp.end || !fl_ready()) {      /* Het du lieu hoac Flash loi giua chung */
        snprintf(line, sizeof line, "# END %lu\r\n", (unsigned long)s_exp.sent);
        say(line);
        s_exp.active = false;
    }
}

static void erase_all(void)
{
    if (!fl_ready()) { say("ERR flash\r\n"); return; }
    say("# Dang xoa toan bo Flash (W25Q64 ~20-100 s), trong luc nay khong ghi log...\r\n");
    s_exp.active = false;                         /* Huy viec xuat dang do */
    if (fl_erase_all()) {
        app_config_t cfg;
        app_config_get(&cfg);
        fl_cfg_save(&cfg);                        /* giu lai nguong dang dung */
        say("OK\r\n");
    } else {
        say("ERR xoa\r\n");
        xEventGroupClearBits(xSysEvents, EVT_FLASH_READY);
    }
}

/* ================= Lenh UART ================= */

static void print_config(void)                    /* Lenh GET */
{
    char l[96], tl[12], th[12], hl[12], hh[12];
    app_config_t c;
    app_config_get(&c);
    app_fmt_c100(tl, sizeof tl, c.t_lo_c100); app_fmt_c100(th, sizeof th, c.t_hi_c100);   /* 2000 -> "20.00" */
    app_fmt_c100(hl, sizeof hl, c.h_lo_c100); app_fmt_c100(hh, sizeof hh, c.h_hi_c100);
    snprintf(l, sizeof l, "# period=%lu ms, temp=%s..%s C, hum=%s..%s %%\r\n",
             (unsigned long)c.period_ms, tl, th, hl, hh);
    say(l);
}

static void print_stat(void)                      /* Lenh STAT */
{
    static const char *const names[] = {"SENSOR", "DISPLAY", "COMM", "IDLE"};   /* Ten cac task can xem stack */
    char l[64];

    snprintf(l, sizeof l, "# heap trong=%u B, it nhat tung con=%u B\r\n",
             (unsigned)xPortGetFreeHeapSize(), (unsigned)xPortGetMinimumEverFreeHeapSize());
    say(l);                                       /* Heap con trong bay gio va luc it nhat */
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
        TaskHandle_t h = xTaskGetHandle(names[i]);   /* Tim task theo ten */
        if (!h) continue;
        snprintf(l, sizeof l, "# stack %-8s con trong it nhat %u word\r\n",
                 names[i], (unsigned)uxTaskGetStackHighWaterMark(h));   /* Phan stack chua tung bi dung toi */
        say(l);
    }
    snprintf(l, sizeof l, "# log da ghi=%lu, mat mau=%lu\r\n",
             (unsigned long)g_log_written, (unsigned long)g_log_dropped);
    say(l);
    if (fl_ready())
        snprintf(l, sizeof l, "# Flash: dang luu %lu/%lu mau\r\n",
                 (unsigned long)fl_count(), (unsigned long)fl_capacity());
    else
        snprintf(l, sizeof l, "# Flash: loi / khong co\r\n");
    say(l);
}

static void run_cmd(const char *line)
{
    app_cmd_t c = app_parse_cmd(line);            /* Doi dong chu thanh loai lenh + tham so */
    app_config_t cfg;
    app_config_get(&cfg);                         /* Ban nhap cau hinh hien tai */

    switch (c.type) {
    case APP_CMD_NONE:                            /* Dong trong: bo qua */
        return;
    case APP_CMD_HELP:
        say("# Lenh: GET | STAT | PERIOD <500..60000 ms> | TEMP <lo> <hi> | HUM <lo> <hi>\r\n"
            "#       TIME YYYY-MM-DD HH:MM:SS | ERASE\r\n"
            "#       DUMP | LAST <n> | LOG YYYY-MM-DD [HH:MM YYYY-MM-DD HH:MM]\r\n");
        return;
    case APP_CMD_DUMP:                            /* Xuat toan bo log */
        export_start("DUMP", UINT32_MAX, NULL);
        return;
    case APP_CMD_LAST:                            /* Xuat n mau moi nhat */
        export_start("LAST", (uint32_t)c.a, NULL);
        return;
    case APP_CMD_LOG:                             /* Xuat theo khoang thoi gian */
        export_start("LOG", UINT32_MAX, &c);
        return;
    case APP_CMD_ERASE:
        erase_all();
        return;
    case APP_CMD_GET:
        print_config();
        return;
    case APP_CMD_STAT:
        print_stat();
        return;
    /* 3 lenh duoi dung break (khong return): sua ban nhap roi roi xuong save_config + OK o cuoi ham */
    case APP_CMD_PERIOD:
        cfg.period_ms = (uint32_t)c.a;
        break;
    case APP_CMD_TEMP:
        cfg.t_lo_c100 = (int16_t)(c.a * 100); cfg.t_hi_c100 = (int16_t)(c.b * 100);    /* 20 -> 2000 (x100) */
        break;
    case APP_CMD_HUM:
        cfg.h_lo_c100 = (uint16_t)(c.a * 100); cfg.h_hi_c100 = (uint16_t)(c.b * 100);
        break;
    case APP_CMD_TIME:
        say(ds3231_set_time(&c.time) == HAL_OK ? "OK\r\n" : "ERR rtc\r\n");   /* Dat gio cho DS3231 */
        return;
    default:                                      /* APP_CMD_INVALID: sai lenh hoac sai gioi han */
        say("ERR lenh sai, go HELP\r\n");
        return;
    }
    save_config(&cfg);                            /* Chi PERIOD/TEMP/HUM toi duoc day */
    say("OK\r\n");
}

/* Gom ky tu UART thanh dong, xu ly khi gap CR/LF */
static void poll_uart_rx(void)
{
    static char line[48];                         /* static: giu gia tri giua cac lan goi, go nua lenh van noi tiep duoc */
    static size_t len;
    static bool overflow;                         /* Dong dai qua 47 ky tu */
    char c;

    while (hal_uart_read(&c, 1, 0) == 1) {        /* Lay het byte dang co trong ong, khong cho */
        if (c == '\r' || c == '\n') {             /* Gap Enter: ket thuc dong */
            line[len] = '\0';
            if (overflow) say("ERR dong qua dai\r\n");
            else          run_cmd(line);
            len = 0;                              /* Bat dau dong moi */
            overflow = false;
        } else if (len < sizeof line - 1) {       /* Con cho (chua 1 byte cho '\0') */
            line[len++] = c;
        } else {
            overflow = true;
        }
    }
}

/* ================= Task ================= */

static void prvCommTask(void *pvParameters)
{
    (void)pvParameters;
    char line[64];

    hal_spi_init();                               /* SPI chi task nay dung nen khoi tao o day */
    say("\r\n# Nhom 14 - Data Logger STM32F103 + FreeRTOS. Go HELP de xem lenh.\r\n");
    if (ds3231_lost_power())
        say("# Canh bao: RTC tung mat nguon, hay dat gio bang lenh TIME\r\n");
    flash_try_mount();                            /* Nhan chip Flash + nap nguong da luu */
    say(APP_CSV_HEADER);                          /* In dong tieu de CSV */

    for (;;) {
        app_sample_t s;
        /* Cho mau co timeout de van xu ly lenh UART deu dan */
        if (xQueueReceive(xLogQueue, &s, pdMS_TO_TICKS(50)) == pdPASS) {   /* Cho mau toi da 50 ms */
            flash_append(&s);                                              /* Ghi Flash */
            int n = app_format_csv(line, sizeof line, &s);
            if (!s_exp.active && n > 0 && n < (int)sizeof line)   /* dang xuat thi khong chen dong */
                hal_uart_write(line, (size_t)n, UART_TIMEOUT);
        }
        if (s_exp.active) export_step();          /* Dang xuat thi lam them 1 mau */
        poll_uart_rx();                           /* Doc lenh go tu may tinh */
    }
}

BaseType_t task_comm_create(void)                 /* Goi trong main.c */
{
    return xTaskCreate(prvCommTask, "COMM", TASK_COMM_STACK, NULL,
                       TASK_COMM_PRIO, &xCommTaskHandle);
}
