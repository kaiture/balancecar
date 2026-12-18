/**
  ******************************************************************************
  * @file    bsp_motor.h
  * @brief   模块3：TB6612 电机驱动（HAL 库）
  *
  * 硬件连接（与拆解文档模块3 一致）：
  *   PWMA（左轮 PWM）<- PA0  = TIM2_CH1，20kHz
  *   PWMB（右轮 PWM）<- PA1  = TIM2_CH2，20kHz
  *   AIN1 / AIN2     <- PB12 / PB13（左轮方向）
  *   BIN1 / BIN2     <- PB14 / PB15（右轮方向）
  *   STBY            <- 硬件接 3.3V（与江协方案一致，不走 IO）
  *   VM 接电池电源，VCC 接 3.3V，共地
  *
  * 符号约定：
  *   PWM > 0 = 正转（车前进方向，具体方向装车后用 MOTOR1_INVERT/MOTOR2_INVERT 校正）
  *   PWM 范围 -100 ~ +100，绝对值为占空比，0 为停止
  ******************************************************************************
  */
#ifndef __BSP_MOTOR_H
#define __BSP_MOTOR_H

#include "stm32f1xx_hal.h"

/* 方向校正宏：若某轮"正 PWM 实际倒转"，把对应宏改为 1，无需改接线 */
#define MOTOR1_INVERT           1       /* Jiangxie left motor */
#define MOTOR2_INVERT           0       /* Jiangxie right motor */

HAL_StatusTypeDef Motor_Init(void);
void Motor_SetPWM(uint8_t ch, int16_t pwm);
void Motor_Stop(void);

#endif /* __BSP_MOTOR_H */
