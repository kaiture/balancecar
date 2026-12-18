/*
 * 文件名：bsp_attitude.h
 * 描述  ：姿态解算（互补滤波）头文件，输出俯仰角 pitch 与俯仰角速度
 * 备注  ：基于 STM32F103 HAL 库
 */
#ifndef __BSP_ATTITUDE_H
#define __BSP_ATTITUDE_H

#include "stm32f1xx_hal.h"
#include "bsp_mpu6050.h"

/* ======================== 安装方向配置 ======================== */
/*
 * 取值说明：
 *   0 = MPU6050 的 X 轴指向车头（使用 AccX / GyroY）
 *   1 = MPU6050 的 Y 轴指向车头（使用 AccY / GyroX）
 * 装好后应确认前倾为正且继续前倾时角速度为正，必要时分别校准两个符号。
 */
#define ATTITUDE_FORWARD_AXIS       0
#define ATTITUDE_PITCH_SIGN         1.0f    /* 显示符号：正=车头前倾（可整体取反） */
#define ATTITUDE_RATE_SIGN          -1.0f   /* 陀螺符号：X前向/Z向上时 GY 与 atan2(AX,AZ) 天生反向，对齐用 -1（与江协 -atan2+GY 等价） */

#define ATTITUDE_COMP_TAU_S         0.245f  /* alpha = 0.98 at 5 ms */

/* ======================== 函数声明 ======================== */
/*
 * 函数名：Attitude_Init
 * 描述  ：姿态解算初始化，pitch 与角速度清零
 * 输入  ：无
 * 输出  ：无
 */
void Attitude_Init(void);

/*
 * 函数名：Attitude_Update
 * 描述  ：用一帧新数据更新互补滤波（使用相邻有效样本的时间差）
 * 输入  ：data-已换算的传感器数据, dt-距上次调用的时间（秒）
 * 输出  ：无
 */
void Attitude_Update(const MPU6050_Data_t *data, float dt);

/*
 * 函数名：Attitude_GetPitch
 * 描述  ：获取当前俯仰角
 * 输入  ：无
 * 输出  ：俯仰角（单位：°，车头前倾为正，具体方向由安装配置决定）
 */
float Attitude_GetPitch(void);

/*
 * 函数名：Attitude_GetPitchRate
 * 描述  ：获取当前俯仰角速度
 * 输入  ：无
 * 输出  ：角速度（单位：°/s）
 */
float Attitude_GetPitchRate(void);

#endif /* __BSP_ATTITUDE_H */
