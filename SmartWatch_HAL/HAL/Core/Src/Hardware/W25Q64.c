/**
  * @file           : W25Q64.c
  * @brief          : W25Q64 SPI NOR Flash 驱动（HAL 库版本）
  * @note           : SPI1 重映射：PB3=SCK, PB4=MISO, PB5=MOSI；CS=PB14
  *                   SPI 模式 0，8-bit，MSB First
  */

#include "Hardware/W25Q64.h"
#include <stddef.h>

extern SPI_HandleTypeDef hspi1;

#define W25Q64_CMD_WRITE_ENABLE   0x06U
#define W25Q64_CMD_READ_STATUS1   0x05U
#define W25Q64_CMD_READ_DATA      0x03U
#define W25Q64_CMD_PAGE_PROGRAM   0x02U
#define W25Q64_CMD_SECTOR_ERASE   0x20U
#define W25Q64_CMD_JEDEC_ID       0x9FU

#define W25Q64_SPI_TIMEOUT_MS     100U
#define W25Q64_BUSY_TIMEOUT_MS    1000U

static int8_t W25Q64_Send(const uint8_t *data, uint16_t len)
{
    if (HAL_SPI_Transmit(&hspi1, (uint8_t *)data, len, W25Q64_SPI_TIMEOUT_MS) != HAL_OK)
    {
        return -1;
    }
    return 0;
}

static int8_t W25Q64_Receive(uint8_t *data, uint16_t len)
{
    if (HAL_SPI_Receive(&hspi1, data, len, W25Q64_SPI_TIMEOUT_MS) != HAL_OK)
    {
        return -1;
    }
    return 0;
}

static int8_t W25Q64_ReadStatus(uint8_t *status)
{
    uint8_t cmd = W25Q64_CMD_READ_STATUS1;
    int8_t ret;

    W25Q64_CS_LOW();
    ret = W25Q64_Send(&cmd, 1U);
    if (ret == 0)
    {
        ret = W25Q64_Receive(status, 1U);
    }
    W25Q64_CS_HIGH();
    return ret;
}

static int8_t W25Q64_WriteEnable(void)
{
    uint8_t cmd = W25Q64_CMD_WRITE_ENABLE;
    uint8_t status;
    uint32_t start;

    W25Q64_CS_LOW();
    if (W25Q64_Send(&cmd, 1U) != 0)
    {
        W25Q64_CS_HIGH();
        return -1;
    }
    W25Q64_CS_HIGH();

    /* 等 WEL 置位，确认写使能生效 */
    start = HAL_GetTick();
    do
    {
        if (W25Q64_ReadStatus(&status) != 0)
        {
            return -1;
        }
        if ((status & 0x02U) != 0U)
        {
            return 0;
        }
    } while ((HAL_GetTick() - start) < 10U);

    return -1;
}

int8_t W25Q64_WaitBusy(uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    uint8_t status;

    do
    {
        if (W25Q64_ReadStatus(&status) != 0)
        {
            return -1;
        }
        if ((status & 0x01U) == 0U)
        {
            return 0;
        }
    } while ((HAL_GetTick() - start) < timeout_ms);

    return -1;
}

uint8_t W25Q64_ReadID(uint8_t id[3])
{
    uint8_t cmd = W25Q64_CMD_JEDEC_ID;
    int8_t ret;

    if (id == NULL)
    {
        return 1U;
    }

    W25Q64_CS_LOW();
    ret = W25Q64_Send(&cmd, 1U);
    if (ret == 0)
    {
        ret = W25Q64_Receive(id, 3U);
    }
    W25Q64_CS_HIGH();

    if (ret != 0)
    {
        return 1U;
    }

    /* Winbond W25Q64: EF 40 17；GD25Q64: C8 40 17 */
    if ((id[1] != 0x40U) || (id[2] != 0x17U))
    {
        return 1U;
    }
    if ((id[0] != 0xEFU) && (id[0] != 0xC8U))
    {
        return 1U;
    }

    return 0U;
}

uint8_t W25Q64_Init(void)
{
    uint8_t id[3];

    W25Q64_CS_HIGH();
    HAL_Delay(20U);  /* 上电到可写需要 tPUW；面包板上留足 20ms 余量 */
    return W25Q64_ReadID(id);
}

int8_t W25Q64_Read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint8_t cmd[4];
    int8_t ret;

    if ((buf == NULL) || (len == 0U) || (addr >= W25Q64_SIZE_BYTES) ||
        (len > (W25Q64_SIZE_BYTES - addr)) || (len > 0xFFFFU))
    {
        return -1;
    }

    cmd[0] = W25Q64_CMD_READ_DATA;
    cmd[1] = (uint8_t)(addr >> 16);
    cmd[2] = (uint8_t)(addr >> 8);
    cmd[3] = (uint8_t)addr;

    W25Q64_CS_LOW();
    ret = W25Q64_Send(cmd, 4U);
    if (ret == 0)
    {
        ret = W25Q64_Receive(buf, (uint16_t)len);
    }
    W25Q64_CS_HIGH();
    return ret;
}

int8_t W25Q64_PageProgram(uint32_t addr, const uint8_t *buf, uint16_t len)
{
    uint8_t cmd[4];
    uint16_t page_offset;
    int8_t ret;

    if ((buf == NULL) || (len == 0U) || (len > W25Q64_PAGE_SIZE) ||
        (addr >= W25Q64_SIZE_BYTES) || (len > (W25Q64_SIZE_BYTES - addr)))
    {
        return -1;
    }

    page_offset = (uint16_t)(addr & (W25Q64_PAGE_SIZE - 1U));
    if (((uint32_t)page_offset + len) > W25Q64_PAGE_SIZE)
    {
        return -1;   /* 不允许跨页 */
    }

    if (W25Q64_WaitBusy(W25Q64_BUSY_TIMEOUT_MS) != 0)
    {
        return -1;
    }
    if (W25Q64_WriteEnable() != 0)
    {
        return -1;
    }

    cmd[0] = W25Q64_CMD_PAGE_PROGRAM;
    cmd[1] = (uint8_t)(addr >> 16);
    cmd[2] = (uint8_t)(addr >> 8);
    cmd[3] = (uint8_t)addr;

    W25Q64_CS_LOW();
    ret = W25Q64_Send(cmd, 4U);
    if (ret == 0)
    {
        ret = W25Q64_Send(buf, len);
    }
    W25Q64_CS_HIGH();

    if (ret != 0)
    {
        return -1;
    }
    return W25Q64_WaitBusy(W25Q64_BUSY_TIMEOUT_MS);
}

int8_t W25Q64_SectorErase(uint32_t addr)
{
    uint8_t cmd[4];
    int8_t ret;

    if ((addr >= W25Q64_SIZE_BYTES) || ((addr % W25Q64_SECTOR_SIZE) != 0U))
    {
        return -1;
    }

    if (W25Q64_WaitBusy(W25Q64_BUSY_TIMEOUT_MS) != 0)
    {
        return -1;
    }
    if (W25Q64_WriteEnable() != 0)
    {
        return -1;
    }

    cmd[0] = W25Q64_CMD_SECTOR_ERASE;
    cmd[1] = (uint8_t)(addr >> 16);
    cmd[2] = (uint8_t)(addr >> 8);
    cmd[3] = (uint8_t)addr;

    W25Q64_CS_LOW();
    ret = W25Q64_Send(cmd, 4U);
    W25Q64_CS_HIGH();

    if (ret != 0)
    {
        return -1;
    }
    return W25Q64_WaitBusy(W25Q64_BUSY_TIMEOUT_MS);
}
