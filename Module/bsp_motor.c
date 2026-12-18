/**
  ******************************************************************************
  * @file    bsp_motor.c
  * @brief   模块3：TB6612 电机驱动（HAL 库）
  *
  * TB6612 真值表（x=A/B）：
  *   IN1=1, IN2=0 -> 正转   IN1=0, IN2=1 -> 反转
  *   IN1=0, IN2=0, PWM=1 -> 滑行   IN1=1, IN2=1 -> 短刹
  *   xPWM 引脚输入 PWM 波形控制转速，占空比 = |pwm|%
  ******************************************************************************
  */
#include "bsp_motor.h"
#include "tim.h"

#include <stdbool.h>

#define MOTOR1_IN1 GPIO_PIN_12
#define MOTOR1_IN2 GPIO_PIN_13
#define MOTOR2_IN1 GPIO_PIN_14
#define MOTOR2_IN2 GPIO_PIN_15

static bool s_Ready;

HAL_StatusTypeDef Motor_Init(void)
{
    /* With STBY high, coast is IN1=IN2=0 and PWM continuously high. */
    GPIOB->BSRR = (uint32_t)(MOTOR1_IN1 | MOTOR1_IN2 | MOTOR2_IN1 | MOTOR2_IN2) << 16;
    __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, __HAL_TIM_GET_AUTORELOAD(&htim2) + 1U);
    __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, __HAL_TIM_GET_AUTORELOAD(&htim2) + 1U);
    /* 发出软件更新事件，使比较寄存器初值在启动 PWM 前生效。 */
    htim2.Instance->EGR = TIM_EGR_UG;
    if (HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_1) != HAL_OK ||
        HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2) != HAL_OK)
    {
        return HAL_ERROR;
    }

    s_Ready = true;
    return HAL_OK;
}

void Motor_SetPWM(uint8_t ch, int16_t pwm)
{
    uint32_t channel;
    uint32_t in1;
    uint32_t in2;
    uint32_t counts;
    uint32_t duty;
    uint32_t direction;

    if (!s_Ready || (ch != 1 && ch != 2))
    {
        return;
    }

    channel = (ch == 1) ? TIM_CHANNEL_1 : TIM_CHANNEL_2;
    in1 = (ch == 1) ? MOTOR1_IN1 : MOTOR2_IN1;
    in2 = (ch == 1) ? MOTOR1_IN2 : MOTOR2_IN2;
    counts = __HAL_TIM_GET_AUTORELOAD(&htim2) + 1U;

    if (pwm > 100) pwm = 100;
    if (pwm < -100) pwm = -100;
    /* 电机方向映射沿用原版。左通道在驱动层取反，右通道保持指令符号。 */
    if ((ch == 1 && MOTOR1_INVERT) || (ch == 2 && MOTOR2_INVERT))
    {
        pwm = -pwm;
    }

    /* 有符号命令的绝对值换算成比较值，命令符号再映射到 TB6612 方向脚。 */
    duty = counts * (uint32_t)(pwm > 0 ? pwm : -pwm) / 100U;
    /* Match the tutorial's normal zero command: PWM low and short brake. */
    /* 普通零 PWM 时方向脚一高一低、PWM 为低，电机短刹。 */
    direction = (pwm > 0 || (pwm == 0 && ch == 1)) ? in1 : in2;
    if ((GPIOB->ODR & (in1 | in2)) != direction)
    {
        GPIOB->BSRR = (in1 | in2) << 16;
        /* Replace the active compare before leaving coast (PWM held high). */
        /* 换向前先更新活动比较值，避免沿用上一段输出的占空比。 */
        __HAL_TIM_DISABLE_OCxPRELOAD(&htim2, channel);
        __HAL_TIM_SET_COMPARE(&htim2, channel, duty);
        __HAL_TIM_ENABLE_OCxPRELOAD(&htim2, channel);
    }
    __HAL_TIM_SET_COMPARE(&htim2, channel, duty);
    GPIOB->BSRR = direction | (((in1 | in2) ^ direction) << 16);
}

/* 故障路径使用滑行。TB6612 的 STBY 已拉高，方向脚全低且 PWM 恒高时输出为高阻。 */
void Motor_Stop(void)
{
    if (s_Ready)
    {
        GPIOB->BSRR = (uint32_t)(MOTOR1_IN1 | MOTOR1_IN2 | MOTOR2_IN1 | MOTOR2_IN2) << 16;
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, __HAL_TIM_GET_AUTORELOAD(&htim2) + 1U);
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, __HAL_TIM_GET_AUTORELOAD(&htim2) + 1U);
    }
}
