/*
 * task_comm - task luu tru & truyen thong (Nguoi 3): ghi log vao Flash, in CSV ra UART,
 * nhan lenh tu may tinh. Uu tien idle + 2, stack 384 word (xem app_cfg.h).
 */
#ifndef TASK_COMM_H                 /* Chong include 2 lan */
#define TASK_COMM_H

#include "FreeRTOS.h"               /* BaseType_t */

/* Tao task; tra pdPASS neu thanh cong. Goi trong main() truoc vTaskStartScheduler() */
BaseType_t task_comm_create(void);

#endif /* TASK_COMM_H */
