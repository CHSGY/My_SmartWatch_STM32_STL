/**
  * @file           : SHT30.h
  * @brief          : SHT30温湿度传感器驱动头文件
  * @author         : CHSGY
  * @date           : 2026-11-29
  *
  * @note           : 仿照MPU6050.h结构，使用独立MyI2C软件I2C总线
  *                   SHT30使用PA8(SCL)/PA9(SDA)，引脚由CubeMX配置为开漏输出
  *                   单次测量模式（高重复性、无时钟拉伸），数据带CRC-8校验
  */

#ifndef __SHT30_H
#define __SHT30_H

#include "main.h"

/**
  * @brief  SHT30初始化（软复位）
  * @retval 无
  * @note   发送软复位命令0x30A2，复位时间max 1ms（数据手册tSR）
  */
void SHT30_Init(void);

/**
  * @brief  触发单次测量
  * @retval 无
  * @note   发送单次测量命令0x2400（高重复性、无时钟拉伸）
  *         测量时长typ 12.5ms / max 15ms（数据手册tMEAS,h）
  *         调用方需等待约20ms后再读取结果
  */
void SHT30_TriggerMeasurement(void);

/**
  * @brief  读取原始温湿度数据（含CRC校验）
  * @param  rawTemperature: 温度原始值指针（16位无符号）
  * @param  rawHumidity: 湿度原始值指针（16位无符号）
  * @retval 0: 数据有效; 1: CRC校验失败（传感器未接线/总线异常）
  * @note   读取6字节：T_msb,T_lsb,T_crc,H_msb,H_lsb,H_crc
  *         温度与湿度各校验前2字节，任一失败返回1
  */
uint8_t SHT30_ReadRaw(uint16_t *rawTemperature, uint16_t *rawHumidity);

/**
  * @brief  读取温湿度物理量
  * @param  temperature: 温度指针，单位：摄氏度（-45~130°C）
  * @param  humidity: 湿度指针，单位：%RH（0~100）
  * @retval 0: 数据有效; 1: CRC校验失败
  * @note   官方换算公式（数据手册4.13节）：
  *         T[°C] = -45 + 175 * S_T / (2^16-1)
  *         RH[%] = 100 * S_RH / (2^16-1)
  */
uint8_t SHT30_Read(float *temperature, float *humidity);

/**
  * @brief  CRC-8校验（数据手册Table 19）
  * @param  data: 待校验数据指针
  * @param  len: 待校验字节数
  * @param  checksum: 传感器返回的CRC字节
  * @retval 0: 校验通过; 1: 校验失败
  * @note   多项式0x31（x8+x5+x4+1），初值0xFF，无输入/输出反转，无最终异或
  */
uint8_t SHT30_CheckCRC(uint8_t *data, uint8_t len, uint8_t checksum);

#endif
