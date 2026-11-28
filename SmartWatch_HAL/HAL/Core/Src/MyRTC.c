/**
  * @file           : MyRTC.c
  * @brief          : RTC驱动（HAL库版本）
  * @author         : CHSGY
  * @date           : 2026-06-06
  *
  * @note           : 从标准库MyRTC移植
  *                   标准库使用秒计数器 + mktime/localtime
  *                   HAL库使用RTC_TimeTypeDef + RTC_DateTypeDef结构体
  *
  *                   STM32F1 的 RTC 只有 32 位秒计数器，HAL 把日期放在
  *                   hrtc.DateToUpdate（RAM）里；每次 HAL_RTC_Init() 都会把
  *                   日期重置为 2000-01-01。因此上电时必须从 TimeStore 恢复
  *                   日期锚点，不能只依赖 BKP_DR1。
  */

#include "MyRTC.h"
#include "TimeStore.h"

extern RTC_HandleTypeDef hrtc;

int16_t MyRTC_Time[] = {2025, 9, 10, 23, 10, 55};

/**
  * @brief  读 RTC 32 位秒计数器（CNTH/CNTL 分两次读，避免跨进位）
  */
static uint32_t MyRTC_ReadCounter(void)
{
    uint32_t hi1;
    uint32_t lo;
    uint32_t hi2;

    do
    {
        hi1 = RTC->CNTH;
        lo = RTC->CNTL;
        hi2 = RTC->CNTH;
    } while (hi1 != hi2);

    return (hi1 << 16) | lo;
}

static uint8_t MyRTC_IsLeapYear(uint16_t year)
{
    if (((year % 4U) == 0U) && ((year % 100U) != 0U))
    {
        return 1U;
    }
    return ((year % 400U) == 0U) ? 1U : 0U;
}

static uint8_t MyRTC_DaysInMonth(uint16_t year, uint8_t month)
{
    static const uint8_t days[12] = {31U, 28U, 31U, 30U, 31U, 30U,
                                     31U, 31U, 30U, 31U, 30U, 31U};

    if ((month < 1U) || (month > 12U))
    {
        return 31U;
    }
    if ((month == 2U) && (MyRTC_IsLeapYear(year) != 0U))
    {
        return 29U;
    }
    return days[month - 1U];
}

/**
  * @brief  给日期加天数（用于 RTC 计数器跨过的天数）
  * @note   1 天 1 天加，2 万天以内启动开销可忽略；超过 2099 年时钳位
  */
static void MyRTC_AddDays(uint16_t *year, uint8_t *month, uint8_t *day, uint32_t days)
{
    while (days > 0U)
    {
        uint8_t dim = MyRTC_DaysInMonth(*year, *month);

        if (*day < dim)
        {
            (*day)++;
        }
        else
        {
            *day = 1U;
            if (*month < 12U)
            {
                (*month)++;
            }
            else
            {
                *month = 1U;
                (*year)++;
                if (*year > 2099U)
                {
                    *year = 2099U;
                    *month = 12U;
                    *day = 31U;
                    return;
                }
            }
        }
        days--;
    }
}

/**
  * @brief  直接设置 RTC 日期和时间
  * @note   先 SetTime 把 CNT 归一化到 24 小时以内，再 SetDate；
  *         否则 HAL_RTC_SetDate 会把超过 24 小时的天数直接减掉。
  */
static void MyRTC_SetDateTime(uint16_t year, uint8_t month, uint8_t day,
                              uint8_t hour, uint8_t minute, uint8_t second)
{
    RTC_TimeTypeDef sTime = {0};
    RTC_DateTypeDef sDate = {0};

    sTime.Hours = hour;
    sTime.Minutes = minute;
    sTime.Seconds = second;

    sDate.Year = (uint8_t)(year - 2000U);
    sDate.Month = month;
    sDate.Date = day;

    (void)HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
    (void)HAL_RTC_SetDate(&hrtc, &sDate, RTC_FORMAT_BIN);

    /* F1 的日期只在 RAM 的 hrtc.DateToUpdate 里，硬件 RTC 只有秒计数器。
     * 即使 HAL_RTC_SetDate 因锁/状态失败，也要把日期强行写回 RAM，
     * 保证 MyRTC_Snapshot() 和 OLED 显示的是我们算出来的日期。 */
    hrtc.DateToUpdate.Year = (uint8_t)(year - 2000U);
    hrtc.DateToUpdate.Month = month;
    hrtc.DateToUpdate.Date = day;
    hrtc.DateToUpdate.WeekDay = 1U;
}

/**
  * @brief  RTC 初始化 + 从 TimeStore 恢复
  * @note   BKP_DR1 有效：VDD 未断（复位/死机），CNT 还在走，只用 Flash 恢复日期锚点；
  *         无效：掉电/拔电池，CNT 已复位，用 Flash 恢复完整时间。
  */
void MyRTC_Init(void)
{
    TimeStore_DateTime rec;
    TimeStore_DateTime now;
    uint8_t rec_ok = (TimeStore_LoadLatest(&rec) == 0U) ? 1U : 0U;
    uint8_t bkp_ok = (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1) == 0xA5A5U) ? 1U : 0U;

    if (rec_ok != 0U)
    {
        /* 2000-01-01 是 HAL_RTC_Init 的默认日期；如果 TimeStore 里最新记录
         * 是这个日期，说明之前有一条“日期没写进去”的坏记录。直接拒绝，
         * 用默认/用户新设置的时间覆盖它，避免它一直是 seq 最大的记录。 */
        if (rec.year == 2000U)
        {
            rec_ok = 0U;
        }
    }

    if (bkp_ok != 0U)
    {
        uint32_t cnt = MyRTC_ReadCounter();
        uint32_t days = cnt / 86400U;
        uint32_t tod = cnt % 86400U;
        uint8_t hour = (uint8_t)(tod / 3600U);
        uint8_t minute = (uint8_t)((tod % 3600U) / 60U);
        uint8_t second = (uint8_t)(tod % 60U);
        uint16_t year;
        uint8_t month;
        uint8_t day;

        if (rec_ok != 0U)
        {
            uint32_t rec_tod = ((uint32_t)rec.hour * 3600U) +
                               ((uint32_t)rec.minute * 60U) +
                               (uint32_t)rec.second;

            year = rec.year;
            month = rec.month;
            day = rec.day;
            MyRTC_AddDays(&year, &month, &day, days);

            /* 记录是 23:59，复位发生在 00:00 之后：跨过零点，日期 +1 */
            if ((days == 0U) && (tod < rec_tod))
            {
                MyRTC_AddDays(&year, &month, &day, 1U);
            }
        }
        else
        {
            /* 有 RTC 计数但没有日期锚点：日期只能给默认值，时间仍然准确 */
            year = 2025U;
            month = 9U;
            day = 10U;
        }

        MyRTC_SetDateTime(year, month, day, hour, minute, second);
    }
    else
    {
        if (rec_ok != 0U)
        {
            MyRTC_SetDateTime(rec.year, rec.month, rec.day,
                              rec.hour, rec.minute, rec.second);
        }
        else
        {
            MyRTC_SetTime();   /* 默认 2025-09-10 23:10:55 */
        }

        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, 0xA5A5U);
    }

    /* 建立基线记录；TimeStore 未就绪时返回失败，不影响启动 */
    if (MyRTC_Snapshot(&now) == 0U)
    {
        (void)TimeStore_Save(&now);
    }
}

/**
  * @brief  设置RTC时间
  * @note   将MyRTC_Time数组的时间写入RTC硬件
  */
void MyRTC_SetTime(void)
{
    MyRTC_SetDateTime((uint16_t)MyRTC_Time[0], (uint8_t)MyRTC_Time[1],
                      (uint8_t)MyRTC_Time[2], (uint8_t)MyRTC_Time[3],
                      (uint8_t)MyRTC_Time[4], (uint8_t)MyRTC_Time[5]);
}

/**
  * @brief  读取RTC时间（单次读 CNT，避免 GetTime/GetDate 两次读的跨零点竞态）
  * @note   将RTC硬件时间读取到MyRTC_Time数组
  */
void MyRTC_ReadTime(void)
{
    TimeStore_DateTime dt;

    if (MyRTC_Snapshot(&dt) == 0U)
    {
        MyRTC_Time[0] = (int16_t)dt.year;
        MyRTC_Time[1] = (int16_t)dt.month;
        MyRTC_Time[2] = (int16_t)dt.day;
        MyRTC_Time[3] = (int16_t)dt.hour;
        MyRTC_Time[4] = (int16_t)dt.minute;
        MyRTC_Time[5] = (int16_t)dt.second;
    }
}

/**
  * @brief  取一次一致的 RTC 快照
  * @param  dt: 输出日期时间
  * @retval 0=成功，1=失败
  * @note   只调用一次 HAL_RTC_GetTime()，日期直接取 hrtc.DateToUpdate，
  *         避免 HAL_RTC_GetDate() 内部第二次读 CNT。
  */
uint8_t MyRTC_Snapshot(TimeStore_DateTime *dt)
{
    RTC_TimeTypeDef sTime = {0};
    RTC_DateTypeDef sDate;

    if (dt == NULL)
    {
        return 1U;
    }
    if (HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN) != HAL_OK)
    {
        return 1U;
    }

    sDate = hrtc.DateToUpdate;

    dt->year = (uint16_t)(sDate.Year + 2000U);
    dt->month = sDate.Month;
    dt->day = sDate.Date;
    dt->hour = sTime.Hours;
    dt->minute = sTime.Minutes;
    dt->second = sTime.Seconds;

    return 0U;
}
