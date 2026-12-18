/*
 * 文件名：bsp_mpu6050.c
 * 描述  ：MPU6050 六轴姿态传感器驱动（软件 I2C 模拟，PB10/PB11）
 * 备注  ：基于 STM32F103 HAL 库
 */
#include "bsp_mpu6050.h"

/* ======================== 私有宏 ======================== */
#define MPU6050_SCL_H()     (MPU6050_SCL_GPIO_PORT->BSRR = MPU6050_SCL_GPIO_PIN)
#define MPU6050_SCL_L()     (MPU6050_SCL_GPIO_PORT->BSRR = (uint32_t)MPU6050_SCL_GPIO_PIN << 16)
#define MPU6050_SDA_H()     (MPU6050_SDA_GPIO_PORT->BSRR = MPU6050_SDA_GPIO_PIN)
#define MPU6050_SDA_L()     (MPU6050_SDA_GPIO_PORT->BSRR = (uint32_t)MPU6050_SDA_GPIO_PIN << 16)
#define MPU6050_SCL_READ()  ((MPU6050_SCL_GPIO_PORT->IDR & MPU6050_SCL_GPIO_PIN) != 0U)
#define MPU6050_SDA_READ()  ((MPU6050_SDA_GPIO_PORT->IDR & MPU6050_SDA_GPIO_PIN) != 0U)

#define MPU6050_INIT_ATTEMPTS 3U

/* ======================== 私有变量 ======================== */
static uint8_t s_I2cAddress = MPU6050_I2C_ADDR_LOW;
static float s_GyroOffsetX = 0.0f;      /* 陀螺 X 轴零偏，单位 °/s */
static float s_GyroOffsetY = 0.0f;      /* 陀螺 Y 轴零偏，单位 °/s */
static float s_GyroOffsetZ = 0.0f;      /* 陀螺 Z 轴零偏，单位 °/s */
static uint32_t s_CyclesPerUs;
static uint8_t s_DwtReady = 0;          /* DWT 周期计数器是否可用 */

/* ======================== 私有函数：微秒延时 ======================== */
/*
 * 函数名：MPU6050_DelayInit
 * 描述  ：使能 DWT 周期计数器，用于精确微秒延时
 * 输入  ：无
 * 输出  ：无
 */
static void MPU6050_DelayInit(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;     /* 打开内核调试跟踪 */
    s_CyclesPerUs = SystemCoreClock / 1000000U;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;                /* 启动周期计数 */
    /* Verify that the counter really advances before using it for delays. */
    {
        uint32_t start = DWT->CYCCNT;
        __NOP();
        __NOP();
        s_DwtReady = (DWT->CYCCNT != start);
    }
}

/*
 * 函数名：MPU6050_DelayUs
 * 描述  ：微秒级延时，DWT 不可用时退化为空循环
 * 输入  ：us-延时微秒数
 * 输出  ：无
 */
static void MPU6050_DelayUs(uint32_t us)
{
    uint32_t start;
    uint32_t ticks;

    if (s_DwtReady == 0)
    {
        volatile uint32_t i = us * 8;                   /* 兜底：72MHz 下约 1us 数次空转 */
        while (i--)
        {
        }
        return;
    }

    start = DWT->CYCCNT;
    ticks = us * s_CyclesPerUs;          /* 1us 对应的内核周期数 */
    while ((DWT->CYCCNT - start) < ticks)
    {
    }
}

/* ======================== 私有函数：软件 I2C ======================== */
/*
 * 函数名：MPU6050_I2C_Start
 * 描述  ：产生 I2C 起始信号（SCL 高电平期间 SDA 由高变低）
 * 输入  ：无
 * 输出  ：无
 */
static void MPU6050_I2C_Start(void)
{
    /* Let SDA rise while SCL is still low for a repeated START. */
    MPU6050_SDA_H();
    MPU6050_DelayUs(5);
    MPU6050_SCL_H();
    MPU6050_DelayUs(5);
    MPU6050_SDA_L();
    MPU6050_DelayUs(5);
    MPU6050_SCL_L();
    MPU6050_DelayUs(2);
}

/*
 * 函数名：MPU6050_I2C_Stop
 * 描述  ：产生 I2C 停止信号（SCL 高电平期间 SDA 由低变高）
 * 输入  ：无
 * 输出  ：无
 */
static void MPU6050_I2C_Stop(void)
{
    MPU6050_SCL_L();
    MPU6050_SDA_L();
    MPU6050_DelayUs(5);
    MPU6050_SCL_H();
    MPU6050_DelayUs(5);
    MPU6050_SDA_H();
    MPU6050_DelayUs(5);
}

/*
 * 函数名：MPU6050_I2C_SendByte
 * 描述  ：发送 1 字节并读取从机应答
 * 输入  ：byte-待发送数据
 * 输出  ：0-收到应答, 1-未收到应答
 */
static uint8_t MPU6050_I2C_SendByte(uint8_t byte)
{
    uint8_t i;
    uint8_t ack;

    for (i = 0; i < 8; i++)
    {
        if ((byte & 0x80) != 0)
        {
            MPU6050_SDA_H();
        }
        else
        {
            MPU6050_SDA_L();
        }
        byte <<= 1;

        MPU6050_DelayUs(2);
        MPU6050_SCL_H();
        MPU6050_DelayUs(2);
        MPU6050_SCL_L();
    }

    /* 第 9 个时钟：释放 SDA，读取从机应答 */
    MPU6050_SDA_H();
    MPU6050_DelayUs(2);
    MPU6050_SCL_H();
    MPU6050_DelayUs(2);
    ack = (MPU6050_SCL_READ() == GPIO_PIN_SET &&
           MPU6050_SDA_READ() == GPIO_PIN_RESET) ? 0 : 1;
    MPU6050_SCL_L();

    return ack;
}

/*
 * 函数名：MPU6050_I2C_RecvByte
 * 描述  ：接收 1 字节并发送应答
 * 输入  ：ack-0 发送应答, 1 发送非应答
 * 输出  ：0-成功, 1-时钟线异常
 */
static uint8_t MPU6050_I2C_RecvByte(uint8_t ack, uint8_t *data)
{
    uint8_t i;
    uint8_t byte = 0;

    MPU6050_SDA_H();                                    /* 主机释放 SDA，交由从机输出 */
    for (i = 0; i < 8; i++)
    {
        MPU6050_DelayUs(2);
        MPU6050_SCL_H();
        MPU6050_DelayUs(2);
        if (MPU6050_SCL_READ() == GPIO_PIN_RESET)
        {
            return 1;
        }
        byte <<= 1;
        if (MPU6050_SDA_READ() == GPIO_PIN_SET)
        {
            byte |= 0x01;
        }
        MPU6050_SCL_L();
    }

    /* 第 9 个时钟：主机发送应答位 */
    if (ack == 0)
    {
        MPU6050_SDA_L();
    }
    else
    {
        MPU6050_SDA_H();
    }
    MPU6050_DelayUs(2);
    MPU6050_SCL_H();
    MPU6050_DelayUs(2);
    if (MPU6050_SCL_READ() == GPIO_PIN_RESET)
    {
        return 1;
    }
    MPU6050_SCL_L();
    MPU6050_DelayUs(1);
    MPU6050_SDA_H();

    *data = byte;
    return 0;
}

/*
 * 函数名：MPU6050_WriteReg
 * 描述  ：向指定寄存器写入 1 字节
 * 输入  ：reg-寄存器地址, data-写入数据
 * 输出  ：0-成功, 1-失败
 */
static uint8_t MPU6050_WriteReg(uint8_t reg, uint8_t data)
{
    uint8_t err;

    if (MPU6050_SCL_READ() == GPIO_PIN_RESET || MPU6050_SDA_READ() == GPIO_PIN_RESET)
    {
        return 1;
    }
    MPU6050_I2C_Start();
    err = MPU6050_I2C_SendByte((uint8_t)(s_I2cAddress << 1)) ||
          MPU6050_I2C_SendByte(reg) || MPU6050_I2C_SendByte(data);
    MPU6050_I2C_Stop();

    return (err == 0) ? 0 : 1;
}

/*
 * 函数名：MPU6050_ReadRegs
 * 描述  ：从指定寄存器开始连续读取多个字节
 * 输入  ：reg-起始寄存器地址, buf-数据缓存, len-读取长度
 * 输出  ：0-成功, 1-失败
 */
static uint8_t MPU6050_ReadRegs(uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t i;
    if (buf == 0 || len == 0 || MPU6050_SCL_READ() == GPIO_PIN_RESET ||
        MPU6050_SDA_READ() == GPIO_PIN_RESET)
    {
        return 1;
    }

    MPU6050_I2C_Start();
    if (MPU6050_I2C_SendByte((uint8_t)(s_I2cAddress << 1)) || MPU6050_I2C_SendByte(reg))
    {
        MPU6050_I2C_Stop();
        return 1;
    }
    MPU6050_I2C_Start();
    /* 先用写方向选择寄存器，再发重复起始，以读方向继续访问同一从机。 */
    if (MPU6050_I2C_SendByte((uint8_t)((s_I2cAddress << 1) | 1U)))
    {
        MPU6050_I2C_Stop();
        return 1;
    }

    for (i = 0; i < len; i++)
    {
        /* 最后一个字节回非应答，结束读取 */
        if (MPU6050_I2C_RecvByte(i + 1U == len, &buf[i]) != 0)
        {
            MPU6050_I2C_Stop();
            return 1;
        }
    }
    MPU6050_I2C_Stop();

    return (MPU6050_SCL_READ() == GPIO_PIN_SET &&
            MPU6050_SDA_READ() == GPIO_PIN_SET) ? 0 : 1;
}

/* Release an interrupted read before probing the sensor again. */
static MPU6050_InitStatus_t MPU6050_ClearBus(void)
{
    uint8_t pulse;

    MPU6050_SDA_H();
    MPU6050_SCL_H();
    MPU6050_DelayUs(10);
    if (MPU6050_SCL_READ() == GPIO_PIN_RESET)
    {
        return MPU6050_INIT_SCL_LOW;
    }
    if (MPU6050_SDA_READ() == GPIO_PIN_SET)
    {
        return MPU6050_INIT_OK;
    }

    /* SDA 被从机拉低时最多补发 9 个时钟脉冲，尝试结束上次未完成的读操作。 */
    for (pulse = 0; pulse < 9 && MPU6050_SDA_READ() == GPIO_PIN_RESET; ++pulse)
    {
        MPU6050_SCL_L();
        MPU6050_DelayUs(5);
        MPU6050_SCL_H();
        MPU6050_DelayUs(5);
        if (MPU6050_SCL_READ() == GPIO_PIN_RESET)
        {
            return MPU6050_INIT_SCL_LOW;
        }
    }
    MPU6050_I2C_Stop();
    if (MPU6050_SCL_READ() == GPIO_PIN_RESET)
    {
        return MPU6050_INIT_SCL_LOW;
    }
    return MPU6050_SDA_READ() == GPIO_PIN_SET ? MPU6050_INIT_OK : MPU6050_INIT_SDA_LOW;
}

/* 按两个可能的 7 位地址读取 WHO_AM_I。AD0 决定地址，WHO_AM_I 用于核对芯片类型。 */
static MPU6050_InitStatus_t MPU6050_FindDevice(MPU6050_InitInfo_t *info)
{
    uint8_t address;
    uint8_t id;

    for (address = MPU6050_I2C_ADDR_LOW; address <= MPU6050_I2C_ADDR_HIGH; ++address)
    {
        s_I2cAddress = address;
        if (MPU6050_ReadRegs(MPU6050_REG_WHO_AM_I, &id, 1) != 0)
        {
            continue;
        }

        info->address = address;
        info->whoAmI = id;
        if (id == MPU6050_WHO_AM_I_VALUE || id == MPU6050_WHO_AM_I_ALT)
        {
            return MPU6050_INIT_OK;
        }
    }
    return info->address == 0 ? MPU6050_INIT_NO_READ : MPU6050_INIT_BAD_ID;
}

static MPU6050_InitStatus_t MPU6050_Configure(MPU6050_InitInfo_t *info)
{
    static const struct
    {
        uint8_t reg;
        uint8_t value;
        uint8_t verifyMask;
    } settings[] = {
        {MPU6050_REG_PWR_MGMT_1,   0x01,                      0},
        {MPU6050_REG_PWR_MGMT_2,   0x00,                      0},
        {MPU6050_REG_SMPLRT_DIV,   MPU6050_SMPLRT_DIV_VALUE,   0xFF},
        {MPU6050_REG_CONFIG,       MPU6050_DLPF_CFG_VALUE,     0x07},
        {MPU6050_REG_GYRO_CONFIG,  MPU6050_GYRO_FS_VALUE,      0x18},
        {MPU6050_REG_ACCEL_CONFIG, MPU6050_ACCEL_FS_VALUE,     0x18}
    };
    unsigned int i;
    uint8_t value;

    for (i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i)
    {
        info->reg = settings[i].reg;
        info->expected = settings[i].value;
        if (MPU6050_WriteReg(info->reg, info->expected) != 0)
        {
            return MPU6050_INIT_WRITE_FAILED;
        }
    }
    HAL_Delay(50);

    for (i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i)
    {
        /* 回读校验分频、滤波和量程表项。掩码只保留必须一致的配置位。 */
        if (settings[i].verifyMask == 0)
        {
            continue;
        }
        info->reg = settings[i].reg;
        info->expected = settings[i].value;
        if (MPU6050_ReadRegs(info->reg, &value, 1) != 0)
        {
            return MPU6050_INIT_VERIFY_READ_FAILED;
        }
        info->observed = value & settings[i].verifyMask;
        if (info->observed != info->expected)
        {
            return MPU6050_INIT_CONFIG_MISMATCH;
        }
    }
    return MPU6050_INIT_OK;
}

MPU6050_InitStatus_t MPU6050_Init(MPU6050_InitInfo_t *info)
{
    GPIO_InitTypeDef gpio = {0};
    MPU6050_InitStatus_t status;
    uint8_t attempt;

    MPU6050_SCL_CLK_ENABLE();
    MPU6050_SDA_CLK_ENABLE();
    MPU6050_SCL_H();
    MPU6050_SDA_H();

    gpio.Pin = MPU6050_SCL_GPIO_PIN | MPU6050_SDA_GPIO_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;  /* The I2C lines use the module's external pull-ups. */
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(MPU6050_SCL_GPIO_PORT, &gpio);

    MPU6050_DelayInit();
    HAL_Delay(200);

    /* 每次尝试依次检查总线、探测器件并配置寄存器。失败时返回最后一次尝试的细节。 */
    for (attempt = 0; attempt < MPU6050_INIT_ATTEMPTS; ++attempt)
    {
        const MPU6050_InitInfo_t empty = {0};
        *info = empty;
        status = MPU6050_ClearBus();
        if (status == MPU6050_INIT_OK)
        {
            status = MPU6050_FindDevice(info);
        }
        if (status == MPU6050_INIT_OK)
        {
            status = MPU6050_Configure(info);
        }
        if (status == MPU6050_INIT_OK)
        {
            return status;
        }
        if (attempt + 1U < MPU6050_INIT_ATTEMPTS)
        {
            HAL_Delay(50);
        }
    }

    return status;
}

/*
 * 函数名：MPU6050_ReadID
 * 描述  ：读取 WHO_AM_I 寄存器，用于确认器件在线
 * 输入  ：无
 * 输出  ：器件 ID（正常为 0x68）, 0-读取失败
 */
uint8_t MPU6050_ReadID(void)
{
    uint8_t id = 0;

    if (MPU6050_ReadRegs(MPU6050_REG_WHO_AM_I, &id, 1) != 0)
    {
        return 0;
    }

    return id;
}

/*
 * 函数名：MPU6050_ReadRaw
 * 描述  ：一次性读取加速度、温度、角速度共 14 字节原始数据
 * 输入  ：raw-原始数据结构体指针
 * 输出  ：0-读取成功, 1-读取失败
 */
uint8_t MPU6050_ReadRaw(MPU6050_RawData_t *raw)
{
    uint8_t buf[14];

    if (raw == 0)
    {
        return 1;
    }

    /* 从 0x3B 开始连续读 14 字节：加速度 6 + 温度 2 + 角速度 6 */
    if (MPU6050_ReadRegs(MPU6050_REG_ACCEL_XOUT_H, buf, 14) != 0)
    {
        return 1;
    }

    /* 寄存器高字节在前。合成后转为有符号 16 位数据，保留各轴正负方向。 */
    raw->AccX  = (int16_t)((buf[0] << 8)  | buf[1]);
    raw->AccY  = (int16_t)((buf[2] << 8)  | buf[3]);
    raw->AccZ  = (int16_t)((buf[4] << 8)  | buf[5]);
    raw->Temp  = (int16_t)((buf[6] << 8)  | buf[7]);
    raw->GyroX = (int16_t)((buf[8] << 8)  | buf[9]);
    raw->GyroY = (int16_t)((buf[10] << 8) | buf[11]);
    raw->GyroZ = (int16_t)((buf[12] << 8) | buf[13]);

    return 0;
}

/*
 * 函数名：MPU6050_ReadData
 * 描述  ：读取并换算为物理量（g、℃、°/s），陀螺数据自动扣除零偏
 * 输入  ：data-物理量结构体指针
 * 输出  ：0-读取成功, 1-读取失败
 */
uint8_t MPU6050_ReadData(MPU6050_Data_t *data)
{
    MPU6050_RawData_t raw;

    if (data == 0)
    {
        return 1;
    }

    if (MPU6050_ReadRaw(&raw) != 0)
    {
        return 1;
    }

    data->AccX  = raw.AccX / MPU6050_ACCEL_LSB_PER_G;
    data->AccY  = raw.AccY / MPU6050_ACCEL_LSB_PER_G;
    data->AccZ  = raw.AccZ / MPU6050_ACCEL_LSB_PER_G;
    data->Temp  = raw.Temp / 340.0f + 36.53f;
    data->GyroX = raw.GyroX / MPU6050_GYRO_LSB_PER_DPS - s_GyroOffsetX;
    data->GyroY = raw.GyroY / MPU6050_GYRO_LSB_PER_DPS - s_GyroOffsetY;
    data->GyroZ = raw.GyroZ / MPU6050_GYRO_LSB_PER_DPS - s_GyroOffsetZ;

    return 0;
}

/*
 * 函数名：MPU6050_CalibrateGyro
 * 描述  ：静止状态下采集多次角速度求平均作为零偏（调用时车身必须静止）
 * 输入  ：sample_num-采样次数，建议 500（约 1 秒）
 * 输出  ：0-校准成功, 1-参数错误或读取失败
 */
uint8_t MPU6050_CalibrateGyro(uint16_t sample_num)
{
    const float gyroLimit = 20.0f * MPU6050_GYRO_LSB_PER_DPS;
    const float gravitySquared = MPU6050_ACCEL_LSB_PER_G * MPU6050_ACCEL_LSB_PER_G;
    uint16_t i;
    int32_t sumX = 0;
    int32_t sumY = 0;
    int32_t sumZ = 0;
    MPU6050_RawData_t raw;

    if (sample_num == 0)
    {
        return 1;
    }

    for (i = 0; i < sample_num; i++)
    {
        float accelerationSquared;
        if (MPU6050_ReadRaw(&raw) != 0)
        {
            return 1;
        }

        /* Reject motion instead of committing a moving-frame average as bias. */
        accelerationSquared = (float)raw.AccX * raw.AccX + (float)raw.AccY * raw.AccY +
                              (float)raw.AccZ * raw.AccZ;
        if (accelerationSquared < 0.64f * gravitySquared ||
            accelerationSquared > 1.44f * gravitySquared ||
            raw.GyroX < -gyroLimit || raw.GyroX > gyroLimit ||
            raw.GyroY < -gyroLimit || raw.GyroY > gyroLimit ||
            raw.GyroZ < -gyroLimit || raw.GyroZ > gyroLimit)
        {
            return 1;
        }
        sumX += raw.GyroX;
        sumY += raw.GyroY;
        sumZ += raw.GyroZ;
        HAL_Delay(5); /* Keep each calibration read at least one sample apart. */
    }

    s_GyroOffsetX = ((float)sumX / (float)sample_num) / MPU6050_GYRO_LSB_PER_DPS;
    s_GyroOffsetY = ((float)sumY / (float)sample_num) / MPU6050_GYRO_LSB_PER_DPS;
    s_GyroOffsetZ = ((float)sumZ / (float)sample_num) / MPU6050_GYRO_LSB_PER_DPS;

    return 0;
}

/*
 * 函数名：MPU6050_GetGyroOffset
 * 描述  ：读取当前保存的陀螺零偏
 * 输入  ：x/y/z-零偏值输出指针（单位：°/s，可为 0 表示不关心）
 * 输出  ：无
 */
void MPU6050_GetGyroOffset(float *x, float *y, float *z)
{
    if (x != 0)
    {
        *x = s_GyroOffsetX;
    }
    if (y != 0)
    {
        *y = s_GyroOffsetY;
    }
    if (z != 0)
    {
        *z = s_GyroOffsetZ;
    }
}
