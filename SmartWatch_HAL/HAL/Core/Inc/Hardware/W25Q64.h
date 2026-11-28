/**
  * @file           : W25Q64.h
  * @brief          : W25Q64 SPI NOR Flash 驱动（HAL 库版本）
  * @note           : SPI1 重映射：PB3=SCK, PB4=MISO, PB5=MOSI；CS=PB14
  */

#ifndef __W25Q64_H
#define __W25Q64_H

#include "main.h"

#define W25Q64_PAGE_SIZE      256U
#define W25Q64_SECTOR_SIZE    4096U
#define W25Q64_SIZE_BYTES     (8U * 1024U * 1024U)

#define W25Q64_CS_LOW()   HAL_GPIO_WritePin(W25Q64_CS_GPIO_Port, W25Q64_CS_Pin, GPIO_PIN_RESET)
#define W25Q64_CS_HIGH()  HAL_GPIO_WritePin(W25Q64_CS_GPIO_Port, W25Q64_CS_Pin, GPIO_PIN_SET)

/* 返回 0 表示成功，非 0 表示失败 */
uint8_t W25Q64_Init(void);
uint8_t W25Q64_ReadID(uint8_t id[3]);
int8_t  W25Q64_Read(uint32_t addr, uint8_t *buf, uint32_t len);
int8_t  W25Q64_PageProgram(uint32_t addr, const uint8_t *buf, uint16_t len);
int8_t  W25Q64_SectorErase(uint32_t addr);
int8_t  W25Q64_WaitBusy(uint32_t timeout_ms);

#endif /* __W25Q64_H */
