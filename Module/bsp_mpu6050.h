/*
 * 文件名：bsp_mpu6050.h
 * 描述  ：MPU6050 六轴姿态传感器驱动头文件（软件 I2C）
 * 备注  ：基于 STM32F103 HAL 库
 */
#ifndef __BSP_MPU6050_H
#define __BSP_MPU6050_H

#include "stm32f1xx_hal.h"

/* ======================== 引脚配置 ======================== */
#define MPU6050_SCL_GPIO_PORT       GPIOB
#define MPU6050_SCL_GPIO_PIN        GPIO_PIN_10
#define MPU6050_SCL_CLK_ENABLE()    __HAL_RCC_GPIOB_CLK_ENABLE()

#define MPU6050_SDA_GPIO_PORT       GPIOB
#define MPU6050_SDA_GPIO_PIN        GPIO_PIN_11
#define MPU6050_SDA_CLK_ENABLE()    __HAL_RCC_GPIOB_CLK_ENABLE()

/* ======================== 器件地址 ======================== */
#define MPU6050_I2C_ADDR_LOW       0x68U
#define MPU6050_I2C_ADDR_HIGH      0x69U

/* ======================== 寄存器地址 ======================== */
#define MPU6050_REG_SMPLRT_DIV      0x19    /* 采样率分频 */
#define MPU6050_REG_CONFIG          0x1A    /* 数字低通滤波 */
#define MPU6050_REG_GYRO_CONFIG     0x1B    /* 陀螺量程 */
#define MPU6050_REG_ACCEL_CONFIG    0x1C    /* 加速度量程 */
#define MPU6050_REG_ACCEL_XOUT_H    0x3B    /* 数据区首地址（加速度/温度/角速度共 14 字节） */
#define MPU6050_REG_PWR_MGMT_1      0x6B    /* 电源管理 1 */
#define MPU6050_REG_PWR_MGMT_2      0x6C    /* 电源管理 2 */
#define MPU6050_REG_WHO_AM_I        0x75    /* 器件 ID */

#define MPU6050_WHO_AM_I_VALUE      0x68    /* 原生 MPU6050 读回值 */
#define MPU6050_WHO_AM_I_ALT        0x70    /* MPU6500 内核兼容芯片读回值，寄存器与 MPU6050 兼容 */

/* ======================== 采样配置 ======================== */
/* Jiangxie 06 IMU range and internal sample rate. TIM1 reads every 10 ms. */
#define MPU6050_SMPLRT_DIV_VALUE    0x07
#define MPU6050_DLPF_CFG_VALUE      0x00
#define MPU6050_GYRO_FS_VALUE       0x18
#define MPU6050_ACCEL_FS_VALUE      0x18

#define MPU6050_GYRO_LSB_PER_DPS    16.4f   /* 陀螺灵敏度 */
#define MPU6050_ACCEL_LSB_PER_G     2048.0f /* 加速度灵敏度 */

/* ======================== 类型定义 ======================== */
/* 原始数据（传感器直接输出的数字量） */
typedef struct
{
    int16_t AccX;
    int16_t AccY;
    int16_t AccZ;
    int16_t Temp;
    int16_t GyroX;
    int16_t GyroY;
    int16_t GyroZ;
} MPU6050_RawData_t;

/* 物理量数据（已换算单位，陀螺已扣除零偏） */
typedef struct
{
    float AccX;     /* 单位：g */
    float AccY;     /* 单位：g */
    float AccZ;     /* 单位：g */
    float Temp;     /* 单位：℃ */
    float GyroX;    /* 单位：°/s */
    float GyroY;    /* 单位：°/s */
    float GyroZ;    /* 单位：°/s */
} MPU6050_Data_t;

typedef enum
{
    MPU6050_INIT_OK,
    MPU6050_INIT_SCL_LOW,
    MPU6050_INIT_SDA_LOW,
    MPU6050_INIT_NO_READ,
    MPU6050_INIT_BAD_ID,
    MPU6050_INIT_WRITE_FAILED,
    MPU6050_INIT_VERIFY_READ_FAILED,
    MPU6050_INIT_CONFIG_MISMATCH
} MPU6050_InitStatus_t;

typedef struct
{
    uint8_t address;    /* 7-bit I2C address, 0 if no identity could be read */
    uint8_t whoAmI;
    uint8_t reg;
    uint8_t expected;
    uint8_t observed;
} MPU6050_InitInfo_t;

/* Initializes and verifies the IMU. info receives details of the last attempt. */
MPU6050_InitStatus_t MPU6050_Init(MPU6050_InitInfo_t *info);

/*
 * 函数名：MPU6050_ReadID
 * 描述  ：读取 WHO_AM_I 寄存器，用于确认器件在线
 * 输入  ：无
 * 输出  ：器件 ID（正常为 0x68）, 0-读取失败
 */
uint8_t MPU6050_ReadID(void);

/*
 * 函数名：MPU6050_ReadRaw
 * 描述  ：一次性读取加速度、温度、角速度共 14 字节原始数据
 * 输入  ：raw-原始数据结构体指针
 * 输出  ：0-读取成功, 1-读取失败
 */
uint8_t MPU6050_ReadRaw(MPU6050_RawData_t *raw);

/*
 * 函数名：MPU6050_ReadData
 * 描述  ：读取并换算为物理量（g、℃、°/s），陀螺数据自动扣除零偏
 * 输入  ：data-物理量结构体指针
 * 输出  ：0-读取成功, 1-读取失败
 */
uint8_t MPU6050_ReadData(MPU6050_Data_t *data);

/*
 * 函数名：MPU6050_CalibrateGyro
 * 描述  ：静止状态下采集多次角速度求平均作为零偏（调用时车身必须静止）
 * 输入  ：sample_num-采样次数，建议 500（约 1 秒）
 * 输出  ：0-校准成功, 1-参数错误或读取失败
 */
uint8_t MPU6050_CalibrateGyro(uint16_t sample_num);

/*
 * 函数名：MPU6050_GetGyroOffset
 * 描述  ：读取当前保存的陀螺零偏
 * 输入  ：x/y/z-零偏值输出指针（单位：°/s，可为 0 表示不关心）
 * 输出  ：无
 */
void MPU6050_GetGyroOffset(float *x, float *y, float *z);

#endif /* __BSP_MPU6050_H */
