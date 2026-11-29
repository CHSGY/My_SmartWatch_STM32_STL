/**
  * @file           : SHT30.c
  * @brief          : SHT30温湿度传感器驱动（HAL库版本）
  * @author         : CHSGY
  * @date           : 2026-11-29
  *
  * @note           : 仿照MPU6050.c结构，使用独立MyI2C模块进行I2C通信
  *                   SHT30使用PA8(SCL)/PA9(SDA)，引脚由CubeMX配置为开漏输出
  *                   单次测量模式：命令0x2400（高重复性、无时钟拉伸）
  *                   数据带CRC-8校验（多项式0x31，初值0xFF）
  *                   协议参数依据：Sensirion SHT3x-DIS数据手册（2015年10月 V1）
  */

#include "Hardware/SHT30.h"
#include "MyI2C.h"
#include "delay.h"

#define SHT30_ADDRESS		0x44		/* SHT30的I2C从机地址（7位，ADDR引脚接GND；接VDD为0x45）*/

/* SHT30命令定义（16位：MSB + LSB）*/
#define SHT30_CMD_MEAS_HIGH	0x2400		/* 单次测量：高重复性，无时钟拉伸（数据手册Table 8）*/
#define SHT30_CMD_SOFT_RESET	0x30A2		/* 软复位（数据手册Table 10）*/

/* 调用宏：简化MyI2C函数调用，隐藏引脚参数 */
#define SHT_I2C_Start()			MyI2C_Start(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, SHT30_SDA_GPIO_Port, SHT30_SDA_Pin)
#define SHT_I2C_Stop()			MyI2C_Stop(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, SHT30_SDA_GPIO_Port, SHT30_SDA_Pin)
#define SHT_I2C_SendByte(Byte)		MyI2C_SendByte(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, SHT30_SDA_GPIO_Port, SHT30_SDA_Pin, Byte)
#define SHT_I2C_ReceiveByte()		MyI2C_ReceiveByte(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, SHT30_SDA_GPIO_Port, SHT30_SDA_Pin)
#define SHT_I2C_SendAck(Ack)		MyI2C_SendAck(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, SHT30_SDA_GPIO_Port, SHT30_SDA_Pin, Ack)
#define SHT_I2C_ReceiveAck()		MyI2C_ReceiveAck(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, SHT30_SDA_GPIO_Port, SHT30_SDA_Pin)

/**
  * @brief  SHT30 CRC-8校验计算（数据手册Table 19）
  * @param  data: 待校验数据指针
  * @param  len: 待校验字节数
  * @retval 计算得到的CRC字节
  * @note   多项式0x31（x8+x5+x4+1），初值0xFF，无输入/输出反转，无最终异或
  */
static uint8_t SHT30_CalcCRC(uint8_t *data, uint8_t len)
{
	uint8_t bit;
	uint8_t i;
	uint8_t crc = 0xFF;			/* 初值0xFF */

	for (i = 0; i < len; i++)
	{
		crc ^= data[i];
		for (bit = 8; bit > 0; bit--)
		{
			if (crc & 0x80)
			{
				crc = (uint8_t)(crc << 1) ^ 0x31;	/* 多项式0x31 */
			}
			else
			{
				crc = (uint8_t)(crc << 1);
			}
		}
	}
	return crc;
}

/**
  * @brief  SHT30 CRC校验
  * @param  data: 待校验数据指针
  * @param  len: 待校验字节数
  * @param  checksum: 传感器返回的CRC字节
  * @retval 0: 校验通过; 1: 校验失败
  */
uint8_t SHT30_CheckCRC(uint8_t *data, uint8_t len, uint8_t checksum)
{
	return (SHT30_CalcCRC(data, len) != checksum) ? 1 : 0;
}

/**
  * @brief  SHT30初始化（软复位）
  * @retval 无
  * @note   Start + 地址(W) + 0x30 + ACK + 0xA2 + ACK + Stop
  *         软复位时间typ 0.5ms / max 1ms（数据手册tSR），延时1.5ms留裕量
  */
void SHT30_Init(void)
{
	SHT_I2C_Start();							/* I2C起始 */
	SHT_I2C_SendByte(SHT30_ADDRESS << 1);			/* 发送从机地址，读写位为0，表示写 */
	SHT_I2C_ReceiveAck();						/* 接收应答 */
	SHT_I2C_SendByte(SHT30_CMD_SOFT_RESET >> 8);	/* 发送软复位命令MSB */
	SHT_I2C_ReceiveAck();						/* 接收应答 */
	SHT_I2C_SendByte(SHT30_CMD_SOFT_RESET & 0xFF);	/* 发送软复位命令LSB */
	SHT_I2C_ReceiveAck();						/* 接收应答 */
	SHT_I2C_Stop();							/* I2C终止 */

	delay_us(1500);							/* 等待软复位完成 */
}

/**
  * @brief  触发单次测量
  * @retval 无
  * @note   Start + 地址(W) + 0x24 + ACK + 0x00 + ACK + Stop
  *         高重复性、无时钟拉伸；测量完成后传感器自动回低功耗
  *         测量时长typ 12.5ms / max 15ms（数据手册tMEAS,h），调用方等待20ms后读取
  */
void SHT30_TriggerMeasurement(void)
{
	SHT_I2C_Start();							/* I2C起始 */
	SHT_I2C_SendByte(SHT30_ADDRESS << 1);			/* 发送从机地址，读写位为0，表示写 */
	SHT_I2C_ReceiveAck();						/* 接收应答 */
	SHT_I2C_SendByte(SHT30_CMD_MEAS_HIGH >> 8);	/* 发送测量命令MSB */
	SHT_I2C_ReceiveAck();						/* 接收应答 */
	SHT_I2C_SendByte(SHT30_CMD_MEAS_HIGH & 0xFF);	/* 发送测量命令LSB */
	SHT_I2C_ReceiveAck();						/* 接收应答 */
	SHT_I2C_Stop();							/* I2C终止 */
}

/**
  * @brief  SHT30读取原始温湿度数据（含CRC校验）
  * @param  rawTemperature: 温度原始值指针，范围：0~65535
  * @param  rawHumidity: 湿度原始值指针，范围：0~65535
  * @retval 0: 数据有效; 1: CRC校验失败（传感器未接线/总线异常/测量未完成）
  * @note   Start + 地址(R) + 连续接收6字节 + Stop
  *         数据格式：T_msb, T_lsb, T_crc, H_msb, H_lsb, H_crc（温度在前）
  *         无时钟拉伸模式下测量未完成时传感器对读指令回NACK，
  *         此时读到的数据无效，由CRC校验兜底
  */
uint8_t SHT30_ReadRaw(uint16_t *rawTemperature, uint16_t *rawHumidity)
{
	uint8_t bytes[6];

	SHT_I2C_Start();								/* I2C起始 */
	SHT_I2C_SendByte((SHT30_ADDRESS << 1) | 0x01);		/* 发送从机地址，读写位为1，表示读 */
	SHT_I2C_ReceiveAck();							/* 接收应答 */

	bytes[0] = SHT_I2C_ReceiveByte();				/* T_msb */
	SHT_I2C_SendAck(0);							/* 应答，继续接收 */
	bytes[1] = SHT_I2C_ReceiveByte();				/* T_lsb */
	SHT_I2C_SendAck(0);
	bytes[2] = SHT_I2C_ReceiveByte();				/* T_crc */
	SHT_I2C_SendAck(0);
	bytes[3] = SHT_I2C_ReceiveByte();				/* H_msb */
	SHT_I2C_SendAck(0);
	bytes[4] = SHT_I2C_ReceiveByte();				/* H_lsb */
	SHT_I2C_SendAck(0);
	bytes[5] = SHT_I2C_ReceiveByte();				/* H_crc */
	SHT_I2C_SendAck(1);							/* 非应答，结束读取 */

	SHT_I2C_Stop();								/* I2C终止 */

	/* CRC校验：温度与湿度各校验前2字节 */
	if (SHT30_CheckCRC(&bytes[0], 2, bytes[2]) != 0)
	{
		return 1;
	}
	if (SHT30_CheckCRC(&bytes[3], 2, bytes[5]) != 0)
	{
		return 1;
	}

	*rawTemperature = ((uint16_t)bytes[0] << 8) | bytes[1];
	*rawHumidity = ((uint16_t)bytes[3] << 8) | bytes[4];
	return 0;
}

/**
  * @brief  SHT30读取温湿度物理量
  * @param  temperature: 温度指针，单位：摄氏度
  * @param  humidity: 湿度指针，单位：%RH
  * @retval 0: 数据有效; 1: CRC校验失败
  * @note   官方换算公式（数据手册4.13节，分母均为2^16-1=65535）：
  *         T[°C] = -45 + 175 * S_T / (2^16-1)
  *         RH[%] = 100 * S_RH / (2^16-1)
  */
uint8_t SHT30_Read(float *temperature, float *humidity)
{
	uint16_t rawT, rawH;

	if (SHT30_ReadRaw(&rawT, &rawH) != 0)
	{
		return 1;
	}

	*temperature = 175.0f * (float)rawT / 65535.0f - 45.0f;
	*humidity = 100.0f * (float)rawH / 65535.0f;
	return 0;
}
