/**
  * @file           : TimeStore.h
  * @brief          : W25Q64 时间记录存储层
  * @note           : 8 个 4KB 扇区、16B 记录、CRC16、环形追加
  */

#ifndef __TIMESTORE_H
#define __TIMESTORE_H

#include "main.h"

#define TIMESTORE_SECTOR_COUNT        8U
#define TIMESTORE_SECTOR_SIZE         4096U
#define TIMESTORE_RECORD_SIZE         16U
#define TIMESTORE_RECORDS_PER_SECTOR  (TIMESTORE_SECTOR_SIZE / TIMESTORE_RECORD_SIZE)
#define TIMESTORE_TIMEOUT_MS          100U

typedef struct
{
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
} TimeStore_DateTime;

/* 返回 0 表示成功，非 0 表示失败 */
uint8_t TimeStore_Init(void);
uint8_t TimeStore_LoadLatest(TimeStore_DateTime *dt);
uint8_t TimeStore_Save(const TimeStore_DateTime *dt);
void    TimeStore_Background(void);

#endif /* __TIMESTORE_H */
