/**
  * @file           : TimeStore.c
  * @brief          : W25Q64 时间记录存储层
  * @note           : 8 个 4KB 扇区、16B 记录、CRC16、环形追加
  *                   记录一旦写坏就跳过，不原地重写
  */

#include "TimeStore.h"
#include "Hardware/W25Q64.h"
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#define TIMESTORE_BASE_ADDR       0x000000U
#define TIMESTORE_MAGIC_0         0x5AU
#define TIMESTORE_MAGIC_1         0x5AU
#define TIMESTORE_FLAG_VALID      0x01U
#define TIMESTORE_CRC_POLY        0x1021U
#define TIMESTORE_CRC_INIT        0xFFFFU

static uint8_t  s_buf[TIMESTORE_RECORD_SIZE];
static uint8_t  s_ready;
static uint8_t  s_active_sector;
static uint16_t s_next_slot;
static uint32_t s_next_seq;
static int8_t   s_spare_sector;
static int8_t   s_garbage_sector;
static uint8_t  s_has_last;
static TimeStore_DateTime s_last_dt;

static uint8_t  s_sector_erased[TIMESTORE_SECTOR_COUNT];
static uint32_t s_sector_last_seq[TIMESTORE_SECTOR_COUNT];

static SemaphoreHandle_t s_mutex;

static uint32_t TimeStore_SectorAddr(uint8_t sector)
{
    return TIMESTORE_BASE_ADDR + ((uint32_t)sector * TIMESTORE_SECTOR_SIZE);
}

static uint32_t TimeStore_Addr(uint8_t sector, uint16_t slot)
{
    return TimeStore_SectorAddr(sector) + ((uint32_t)slot * TIMESTORE_RECORD_SIZE);
}

static uint16_t TimeStore_Crc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = TIMESTORE_CRC_INIT;
    uint16_t i;
    uint8_t bit;

    for (i = 0U; i < len; i++)
    {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = (uint16_t)((crc << 1) ^ TIMESTORE_CRC_POLY);
            }
            else
            {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

static void TimeStore_Encode(uint8_t *buf, const TimeStore_DateTime *dt, uint32_t seq)
{
    uint16_t crc;

    buf[0] = TIMESTORE_MAGIC_0;
    buf[1] = TIMESTORE_MAGIC_1;
    buf[2] = (uint8_t)(seq & 0xFFU);
    buf[3] = (uint8_t)((seq >> 8) & 0xFFU);
    buf[4] = (uint8_t)((seq >> 16) & 0xFFU);
    buf[5] = (uint8_t)((seq >> 24) & 0xFFU);
    buf[6] = (uint8_t)(dt->year & 0xFFU);
    buf[7] = (uint8_t)((dt->year >> 8) & 0xFFU);
    buf[8] = dt->month;
    buf[9] = dt->day;
    buf[10] = dt->hour;
    buf[11] = dt->minute;
    buf[12] = dt->second;
    buf[13] = TIMESTORE_FLAG_VALID;

    crc = TimeStore_Crc16(buf, 14U);
    buf[14] = (uint8_t)(crc & 0xFFU);
    buf[15] = (uint8_t)((crc >> 8) & 0xFFU);
}

static uint8_t TimeStore_Decode(const uint8_t *buf, uint32_t *seq, TimeStore_DateTime *dt)
{
    uint16_t crc;
    uint32_t s;
    TimeStore_DateTime d;

    if ((buf[0] != TIMESTORE_MAGIC_0) || (buf[1] != TIMESTORE_MAGIC_1) ||
        (buf[13] != TIMESTORE_FLAG_VALID))
    {
        return 0U;
    }

    crc = TimeStore_Crc16(buf, 14U);
    if ((buf[14] != (uint8_t)(crc & 0xFFU)) || (buf[15] != (uint8_t)((crc >> 8) & 0xFFU)))
    {
        return 0U;
    }

    s = ((uint32_t)buf[2]) |
        ((uint32_t)buf[3] << 8) |
        ((uint32_t)buf[4] << 16) |
        ((uint32_t)buf[5] << 24);
    if (s == 0U)
    {
        return 0U;
    }

    d.year = (uint16_t)((uint16_t)buf[6] | ((uint16_t)buf[7] << 8));
    d.month = buf[8];
    d.day = buf[9];
    d.hour = buf[10];
    d.minute = buf[11];
    d.second = buf[12];

    if ((d.year < 2000U) || (d.year > 2099U) ||
        (d.month < 1U) || (d.month > 12U) ||
        (d.day < 1U) || (d.day > 31U) ||
        (d.hour > 23U) || (d.minute > 59U) || (d.second > 59U))
    {
        return 0U;
    }

    *seq = s;
    *dt = d;
    return 1U;
}

static uint8_t TimeStore_EraseAll(void)
{
    uint8_t sector;

    for (sector = 0U; sector < TIMESTORE_SECTOR_COUNT; sector++)
    {
        if (W25Q64_SectorErase(TimeStore_SectorAddr(sector)) != 0)
        {
            return 1U;
        }
    }
    return 0U;
}

uint8_t TimeStore_Init(void)
{
    uint8_t sector;
    uint16_t slot;
    uint8_t i;
    uint8_t has_valid = 0U;
    uint8_t erased_count = 0U;
    uint32_t max_seq = 0U;
    uint8_t max_sector = 0U;
    uint16_t max_slot = 0U;
    TimeStore_DateTime max_dt;
    int8_t spare = -1;

    s_ready = 0U;
    s_has_last = 0U;
    s_spare_sector = -1;
    s_garbage_sector = -1;

    if (s_mutex == NULL)
    {
        s_mutex = xSemaphoreCreateMutex();
    }

    for (sector = 0U; sector < TIMESTORE_SECTOR_COUNT; sector++)
    {
        uint8_t all_ff = 1U;

        s_sector_erased[sector] = 1U;
        s_sector_last_seq[sector] = 0U;

        for (slot = 0U; slot < TIMESTORE_RECORDS_PER_SECTOR; slot++)
        {
            uint32_t seq;
            TimeStore_DateTime dt;

            if (W25Q64_Read(TimeStore_Addr(sector, slot), s_buf, TIMESTORE_RECORD_SIZE) != 0)
            {
                return 1U;
            }

            for (i = 0U; i < TIMESTORE_RECORD_SIZE; i++)
            {
                if (s_buf[i] != 0xFFU)
                {
                    all_ff = 0U;
                    break;
                }
            }

            if (TimeStore_Decode(s_buf, &seq, &dt) != 0U)
            {
                if (seq > s_sector_last_seq[sector])
                {
                    s_sector_last_seq[sector] = seq;
                }
                if ((has_valid == 0U) || (seq > max_seq))
                {
                    has_valid = 1U;
                    max_seq = seq;
                    max_sector = sector;
                    max_slot = slot;
                    max_dt = dt;
                }
            }
        }

        if (all_ff != 0U)
        {
            s_sector_erased[sector] = 1U;
            erased_count++;
        }
        else
        {
            s_sector_erased[sector] = 0U;
        }
    }

    if (has_valid == 0U)
    {
        if (erased_count < TIMESTORE_SECTOR_COUNT)
        {
            if (TimeStore_EraseAll() != 0U)
            {
                return 1U;
            }
        }

        s_active_sector = 0U;
        s_next_slot = 0U;
        s_next_seq = 1U;
        s_spare_sector = 1;
        s_ready = 1U;
        return 0U;
    }

    s_active_sector = max_sector;
    s_next_slot = (uint16_t)(max_slot + 1U);
    s_next_seq = max_seq + 1U;
    if (s_next_seq == 0U)
    {
        s_next_seq = 1U;
    }
    s_last_dt = max_dt;
    s_has_last = 1U;

    for (sector = 0U; sector < TIMESTORE_SECTOR_COUNT; sector++)
    {
        if ((sector != s_active_sector) && (s_sector_erased[sector] != 0U))
        {
            spare = (int8_t)sector;
            break;
        }
    }

    if (spare < 0)
    {
        uint32_t oldest_seq = 0xFFFFFFFFU;
        int8_t oldest = -1;

        for (sector = 0U; sector < TIMESTORE_SECTOR_COUNT; sector++)
        {
            if (sector == s_active_sector)
            {
                continue;
            }
            if (s_sector_last_seq[sector] < oldest_seq)
            {
                oldest_seq = s_sector_last_seq[sector];
                oldest = (int8_t)sector;
            }
        }

        if (oldest < 0)
        {
            return 1U;
        }
        if (W25Q64_SectorErase(TimeStore_SectorAddr((uint8_t)oldest)) != 0)
        {
            return 1U;
        }
        spare = oldest;
    }

    s_spare_sector = spare;
    s_ready = 1U;
    return 0U;
}

uint8_t TimeStore_LoadLatest(TimeStore_DateTime *dt)
{
    if ((s_ready == 0U) || (s_has_last == 0U) || (dt == NULL))
    {
        return 1U;
    }

    *dt = s_last_dt;
    return 0U;
}

uint8_t TimeStore_Save(const TimeStore_DateTime *dt)
{
    uint8_t locked = 0U;
    uint8_t result = 1U;
    uint32_t addr;

    if ((s_ready == 0U) || (dt == NULL))
    {
        return 1U;
    }

    if ((s_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
    {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(TIMESTORE_TIMEOUT_MS)) != pdTRUE)
        {
            return 1U;
        }
        locked = 1U;
    }

    if (s_next_slot >= TIMESTORE_RECORDS_PER_SECTOR)
    {
        if (s_spare_sector < 0)
        {
            goto exit;
        }
        s_garbage_sector = (int8_t)s_active_sector;
        s_active_sector = (uint8_t)s_spare_sector;
        s_spare_sector = -1;
        s_next_slot = 0U;
    }

    if (s_next_slot >= TIMESTORE_RECORDS_PER_SECTOR)
    {
        goto exit;
    }

    TimeStore_Encode(s_buf, dt, s_next_seq);
    addr = TimeStore_Addr(s_active_sector, s_next_slot);

    if (W25Q64_PageProgram(addr, s_buf, TIMESTORE_RECORD_SIZE) != 0)
    {
        s_next_slot++;
        goto exit;
    }

    {
        uint8_t rd[TIMESTORE_RECORD_SIZE];
        if ((W25Q64_Read(addr, rd, TIMESTORE_RECORD_SIZE) != 0) ||
            (memcmp(s_buf, rd, TIMESTORE_RECORD_SIZE) != 0))
        {
            s_next_slot++;
            goto exit;
        }
    }

    s_last_dt = *dt;
    s_has_last = 1U;
    s_next_seq++;
    if (s_next_seq == 0U)
    {
        s_next_seq = 1U;
    }
    s_next_slot++;
    result = 0U;

exit:
    if (locked != 0U)
    {
        xSemaphoreGive(s_mutex);
    }
    return result;
}

void TimeStore_Background(void)
{
    uint8_t locked = 0U;

    if (s_ready == 0U)
    {
        return;
    }

    if ((s_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
    {
        if (xSemaphoreTake(s_mutex, 0U) != pdTRUE)
        {
            return;
        }
        locked = 1U;
    }

    if (s_garbage_sector >= 0)
    {
        if (W25Q64_SectorErase(TimeStore_SectorAddr((uint8_t)s_garbage_sector)) == 0)
        {
            s_spare_sector = s_garbage_sector;
            s_garbage_sector = -1;
        }
    }

    if (locked != 0U)
    {
        xSemaphoreGive(s_mutex);
    }
}

