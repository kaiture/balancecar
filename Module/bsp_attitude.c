/*
 * 文件名：bsp_attitude.c
 * 描述  ：姿态解算（互补滤波），由加速度计角度与陀螺积分角速度融合出 pitch
 * 备注  ：基于 STM32F103 HAL 库
 */
#include "bsp_attitude.h"
#include <math.h>
#include <stdbool.h>

/* ======================== 私有变量 ======================== */
static bool s_HasPitch;
static float s_Pitch = 0.0f;        /* 俯仰角，单位 ° */
static float s_PitchRate = 0.0f;    /* 俯仰角速度，单位 °/s */

/* ======================== 对外函数 ======================== */
/*
 * 函数名：Attitude_Init
 * 描述  ：姿态解算初始化，pitch 与角速度清零
 * 输入  ：无
 * 输出  ：无
 */
void Attitude_Init(void)
{
    s_HasPitch = false;
    s_Pitch = 0.0f;
    s_PitchRate = 0.0f;
}

/*
 * 函数名：Attitude_Update
 * 描述  ：用一帧新数据更新互补滤波（使用相邻有效样本的时间差）
 * 输入  ：data-已换算的传感器数据, dt-距上次调用的时间（秒）
 * 输出  ：无
 */
void Attitude_Update(const MPU6050_Data_t *data, float dt)
{
    float AccPitch;
    float GyroPitch;
    float alpha;
    float AccValue;
    float RateValue;

    if (data == 0 || dt <= 0.0f)
    {
        return;
    }

    /* 1. 按安装方向选取俯仰轴对应的加速度轴和陀螺轴 */
#if (ATTITUDE_FORWARD_AXIS == 0)
    AccValue = data->AccX;
    RateValue = data->GyroY;
#else
    AccValue = data->AccY;
    RateValue = data->GyroX;
#endif

    /* 2. 加速度计直接算出的角度（atan2 对全角度有效，比 asin 稳定） */
    AccPitch = atan2f(AccValue, data->AccZ) * 57.2957795f * ATTITUDE_PITCH_SIGN;

    s_PitchRate = RateValue * ATTITUDE_RATE_SIGN;
    if (!s_HasPitch)
    {
        s_Pitch = AccPitch;
        s_HasPitch = true;
        return;
    }

    GyroPitch = s_Pitch + s_PitchRate * dt;
    alpha = ATTITUDE_COMP_TAU_S / (ATTITUDE_COMP_TAU_S + dt);
    s_Pitch = alpha * GyroPitch + (1.0f - alpha) * AccPitch;
}

/*
 * 函数名：Attitude_GetPitch
 * 描述  ：获取当前俯仰角
 * 输入  ：无
 * 输出  ：俯仰角（单位：°）
 */
float Attitude_GetPitch(void)
{
    return s_Pitch;
}

/*
 * 函数名：Attitude_GetPitchRate
 * 描述  ：获取当前俯仰角速度
 * 输入  ：无
 * 输出  ：角速度（单位：°/s）
 */
float Attitude_GetPitchRate(void)
{
    return s_PitchRate;
}
