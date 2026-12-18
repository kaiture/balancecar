/* Controller, screen and Bluetooth commands ported from Jiangxie Technology,
   Balance Car Tutorial, 06 - Controller Optimization. */
#include "balance_app.h"
#include "PID.h"
#include "bsp_motor.h"
#include "bsp_mpu6050.h"
#include "bsp_oled.h"
#include "jiangxie_font6x8.h"
#include "tim.h"
#include "usart.h"
#include <math.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* TIM1 每 1 ms 产生一次更新事件，各任务按自己的计数周期运行。 */
#define ANGLE_PERIOD_MS 10U
#define SPEED_PERIOD_MS 50U
#define KEY_PERIOD_MS   20U
#define JOYSTICK_TIMEOUT_MS 500U
#define BLUETOOTH_FRAME_SIZE 224U
#define ANGLE_TRIM_LIMIT_DEG 20.0f

/* 直立环以俯仰角为反馈，输出用于产生两轮的平均 PWM。OutOffset 补偿电机低占空比时的死区。 */
static PID_t AnglePID = {
    .Kp = 4.0f, .Ki = 0.00f, .Kd = 5.0f,
    .OutMax = 100.0f, .OutMin = -100.0f, .OutOffset = 3.0f,
    .ErrorIntMax = 600.0f, .ErrorIntMin = -600.0f
};
/* 速度环以平均轮速为反馈，输出单位为度0作为直立环的目标角度。 */
static PID_t SpeedPID = {
    .Kp = 6.0f, .Ki = 0.03f, .Kd = 0.0f,
    .OutMax = 20.0f, .OutMin = -20.0f,
    .ErrorIntMax = 150.0f, .ErrorIntMin = -150.0f
};
/* 转向环用左轮速度减右轮速度作为反馈。默认增益均为零，设定增益后才会产生差动 PWM。 */
static PID_t TurnPID = {
    .Kp = 4.0f, .Ki = 3.0f, .Kd = 0.0f,
    .OutMax = 50.0f, .OutMin = -50.0f,
    .ErrorIntMax = 20.0f, .ErrorIntMin = -20.0f
};

/* 静态变量上电清零。runFlag 控制闭环使能，imuValid 记录最近一次姿态读取是否有效。 */
static bool runFlag;
static bool imuValid;
static float angle;
/* 加到加速度俯仰角上的有符号校准量，蓝牙修改后由姿态融合逐渐带到直立环。 */
static volatile float angleTrimDeg = -0.5f;
static int32_t gyroY;
static int16_t turnPwm;
static float aveSpeed;
static float difSpeed;
static uint16_t lastLeftCount;
static uint16_t lastRightCount;
/* Keil 调试用。TimerErrorFlag 记录回调超期，TimerCount 保存回调结束时的定时器计数。 */
volatile uint8_t TimerErrorFlag;
volatile uint16_t TimerCount;

/* USART2 中断收包，主循环解析。packetReady 为真时，接收中断暂停写入这块缓冲区。 */
static uint8_t rxByte;
static char rxPacket[BLUETOOTH_FRAME_SIZE];
static uint8_t rxLength;
static bool receivingPacket;
static volatile bool packetReady;
/* 中断发送期间保留完整回包，直到 USART2 发送完毕。 */
static char pidReply[BLUETOOTH_FRAME_SIZE];
static volatile uint32_t lastJoystickTick;
static volatile bool joystickActive;
static uint8_t displayBuffer[OLED_PAGES][OLED_WIDTH];
static uint8_t displayPage;

/* 按键上拉，低电平表示按下。多个键同时按下时，按检查顺序返回键值。 */
static uint8_t KeyState(void)
{
    if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_1) == GPIO_PIN_RESET) return 1;
    if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0) == GPIO_PIN_RESET) return 2;
    if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_5) == GPIO_PIN_RESET) return 3;
    if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_4) == GPIO_PIN_RESET) return 4;
    return 0;
}

static void ScanKeys(void)
{
    static uint8_t previous;
    uint8_t current = KeyState();

    /* 每 20 ms 扫描一次。从 PB1 按下变为无按键时切换启停。 */
    if (current == 0 && previous == 1)
    {
        if (runFlag)
        {
            runFlag = false;
        }
        else if (imuValid && fabsf(angle) <= 50.0f)
        {
            /* 重新启用时清除三个环的历史误差和目标值，同时清除旧的差动 PWM。 */
            PID_Init(&AnglePID);
            PID_Init(&SpeedPID);
            PID_Init(&TurnPID);
            turnPwm = 0;
            runFlag = true;
        }
    }
    previous = current;
}

static int16_t LimitPwm(int16_t pwm)
{
    if (pwm > 100) return 100;
    if (pwm < -100) return -100;
    return pwm;
}

static void UpdateAngle(void)
{
    MPU6050_RawData_t raw;
    float accAngle;
    float gyroAngle;
    int16_t averagePwm;

    /* 通信失败或加速度三轴全零时撤销使能并滑行停机。读数恢复后需再次操作 PB1。 */
    if (MPU6050_ReadRaw(&raw) != 0 ||
        (raw.AccX == 0 && raw.AccY == 0 && raw.AccZ == 0))
    {
        imuValid = false;
        runFlag = false;
        Motor_Stop();
        return;
    }

    imuValid = true;
    /* 江协原版用固定的 16 个原始计数补偿 Y 轴陀螺仪零偏。 */
    gyroY = (int32_t)raw.GyroY - 16;
    /* 由 X/Z 方向的加速度估算俯仰角，弧度转成度后加上安装零点的校准量。 */
    accAngle = -atan2f((float)raw.AccX, (float)raw.AccZ) / 3.14159f * 180.0f + angleTrimDeg;
    /* 把原始 GY 换算为度每秒，再乘 0.01 秒，得到本周期的角度增量。 */
    gyroAngle = angle + (float)gyroY / 32768.0f * 2000.0f * 0.01f;
    /* 陀螺预测值占 99%，用于跟随转动。加速度角占 1%，用于逐渐修正积分漂移。 */
    angle = 0.01f * accAngle + 0.99f * gyroAngle;
    /* 融合角绝对值超过 50 度时撤销使能，本周期进入下面的零 PWM 短刹分支。 */
    if (fabsf(angle) > 50.0f)
    {
        runFlag = false;
    }

    if (runFlag)
    {
        AnglePID.Actual = angle;
        PID_Update(&AnglePID);
        /* 沿用原版控制方向，对直立环输出取负，再把半个差动量加到左轮、减到右轮。 */
        averagePwm = (int16_t)-AnglePID.Out;
        Motor_SetPWM(1, LimitPwm(averagePwm + turnPwm / 2));
        Motor_SetPWM(2, LimitPwm(averagePwm - turnPwm / 2));
    }
    else
    {
        Motor_SetPWM(1, 0);
        Motor_SetPWM(2, 0);
    }
}

/* 定时器持续计数。两次读数按 16 位回绕作差，随后解释为有符号增量。 */
static int32_t EncoderDelta(TIM_HandleTypeDef *timer, uint16_t *previous)
{
    uint16_t count = (uint16_t)__HAL_TIM_GET_COUNTER(timer);
    uint16_t delta = (uint16_t)(count - *previous);
    *previous = count;
    return delta < 32768U ? (int32_t)delta : (int32_t)delta - 65536;
}

static void UpdateSpeedAndTurn(void)
{
    /* 按原版系数换算轮速。44 为编码器计数系数，0.05 为测速周期，9.6 为减速比换算系数。 */
    float leftSpeed = EncoderDelta(&htim3, &lastLeftCount) / 44.0f / 0.05f / 9.6f;
    float rightSpeed = -EncoderDelta(&htim4, &lastRightCount) / 44.0f / 0.05f / 9.6f;
    aveSpeed = (leftSpeed + rightSpeed) / 2.0f;
    difSpeed = leftSpeed - rightSpeed;

    if (joystickActive && HAL_GetTick() - lastJoystickTick >= JOYSTICK_TIMEOUT_MS)
    {
        SpeedPID.Target = 0.0f;
        TurnPID.Target = 0.0f;
        joystickActive = false;
    }

    if (runFlag)
    {
        SpeedPID.Actual = aveSpeed;
        PID_Update(&SpeedPID);
        /* 速度环输出目标俯仰角，下一次直立环计算时使用。 */
        AnglePID.Target = -SpeedPID.Out;

        TurnPID.Actual = difSpeed;
        PID_Update(&TurnPID);
        /* 转向输出保持到下一次 50 ms 更新，期间每次直立环计算都使用这个差动量。 */
        turnPwm = -(int16_t)TurnPID.Out;
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *timer)
{
    static uint8_t angleTicks;
    static uint8_t speedTicks;
    static uint8_t keyTicks;

    if (timer->Instance != TIM1)
    {
        return;
    }
    /* 同一毫秒内先检查启停，再更新直立环，最后更新速度和转向环。 */
    if (++keyTicks == KEY_PERIOD_MS)
    {
        keyTicks = 0;
        ScanKeys();
    }
    if (++angleTicks == ANGLE_PERIOD_MS)
    {
        angleTicks = 0;
        UpdateAngle();
    }
    if (++speedTicks == SPEED_PERIOD_MS)
    {
        speedTicks = 0;
        UpdateSpeedAndTurn();
    }
    /* PC13 板载 LED 低电平点亮，用来指示闭环使能状态。 */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, runFlag ? GPIO_PIN_RESET : GPIO_PIN_SET);

    /* HAL 已清除触发本次回调的更新标志。再次读到置位说明执行期间遇到了下一次更新。 */
    if (__HAL_TIM_GET_FLAG(timer, TIM_FLAG_UPDATE) != RESET)
    {
        TimerErrorFlag = 1;
        __HAL_TIM_CLEAR_FLAG(timer, TIM_FLAG_UPDATE);
    }
    TimerCount = (uint16_t)__HAL_TIM_GET_COUNTER(timer);
}

/* 协议帧由方括号包住。主循环就地解析完整包，解析期间缓冲区保留给主循环。 */
static void ReceiveBluetoothByte(uint8_t byte)
{
    if (packetReady)
    {
        return;
    }
    if (byte == '[')
    {
        rxLength = 0;
        receivingPacket = true;
    }
    else if (receivingPacket && byte == ']')
    {
        rxPacket[rxLength] = '\0';
        receivingPacket = false;
        packetReady = true;
    }
    else if (receivingPacket)
    {
        /* 末尾预留字符串结束符，超长包和含不可打印字符的包会被丢弃。 */
        if (rxLength < sizeof(rxPacket) - 1U && byte >= 32 && byte <= 126)
        {
            rxPacket[rxLength++] = (char)byte;
        }
        else
        {
            receivingPacket = false;
        }
    }
}

/* 每收到一个字节，推进收包状态，再提交下一次单字节中断接收。 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart->Instance == USART2)
    {
        ReceiveBluetoothByte(rxByte);
        HAL_UART_Receive_IT(uart, &rxByte, 1);
    }
}

/* 串口出错时放弃未收完的帧。HAL 已结束接收时重新挂起接收。 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart->Instance == USART2)
    {
        receivingPacket = false;
        if (uart->RxState == HAL_UART_STATE_READY)
        {
            HAL_UART_Receive_IT(uart, &rxByte, 1);
        }
    }
}

/* 就地切分逗号字段。保留空字段，避免后续参数错位。 */
static char *TakeField(char **remaining)
{
    char *field = *remaining;
    if (field != NULL)
    {
        char *separator = strchr(field, ',');
        if (separator != NULL)
        {
            *separator++ = '\0';
        }
        *remaining = separator;
    }
    return field;
}

/* 前十项是旧协议字段，支持角度零点的上位机多读写最后一项。 */
static const struct { const char *name; volatile float *parameter; } pidParameters[] = {
    {"AngleKp", &AnglePID.Kp}, {"AngleKi", &AnglePID.Ki}, {"AngleKd", &AnglePID.Kd},
    {"SpeedKp", &SpeedPID.Kp}, {"SpeedKi", &SpeedPID.Ki}, {"SpeedKd", &SpeedPID.Kd},
    {"TurnKp", &TurnPID.Kp}, {"TurnKi", &TurnPID.Ki}, {"TurnKd", &TurnPID.Kd},
    {"Offset", &AnglePID.OutOffset}, {"AngleTrim", &angleTrimDeg}
};
#define PID_PARAMETER_COUNT (sizeof(pidParameters) / sizeof(pidParameters[0]))
#define LEGACY_PID_PARAMETER_COUNT (PID_PARAMETER_COUNT - 1U)

static bool ParsePidValue(const char *field, unsigned index, float *value)
{
    char *end;
    double number;
    double limit = index == LEGACY_PID_PARAMETER_COUNT ? ANGLE_TRIM_LIMIT_DEG : 1.0e6;

    if (field == NULL)
    {
        return false;
    }
    number = strtod(field, &end);
    if (end == field || *end != '\0' || !(number >= -limit && number <= limit))
    {
        return false;
    }
    *value = (float)number;
    return true;
}

static void SetSlider(const char *name, const char *field)
{
    for (unsigned i = 0; i < PID_PARAMETER_COUNT; ++i)
    {
        if (strcmp(name, pidParameters[i].name) == 0)
        {
            float value;
            if (!ParsePidValue(field, i, &value))
            {
                return;
            }
            uint32_t primask = __get_PRIMASK();
            /* TIM1 中断会读取这些参数。解析在主循环完成，只在提交时短暂屏蔽中断。 */
            __disable_irq();
            *pidParameters[i].parameter = value;
            __set_PRIMASK(primask);
            return;
        }
    }
}

static void HandlePidRequest(char *fields)
{
    const char *action = TakeField(&fields);
    const char *requestId = TakeField(&fields);
    char *end;
    unsigned long id;
    unsigned count;
    const char *error = NULL;
    float values[PID_PARAMETER_COUNT];
    int length;

    /* 上位机收到回复后才发下一帧。TX 和 RX 在 HAL 中分别管理状态。 */
    if (action == NULL || requestId == NULL || requestId[0] < '0' ||
        requestId[0] > '9' || huart2.gState != HAL_UART_STATE_READY)
    {
        return;
    }
    id = strtoul(requestId, &end, 10);
    if (*end != '\0' || id == 0 || id > 65535UL)
    {
        return;
    }

    count = (strcmp(action, "getall") == 0 || strcmp(action, "setall") == 0)
        ? PID_PARAMETER_COUNT : LEGACY_PID_PARAMETER_COUNT;
    if (strcmp(action, "set") == 0 || strcmp(action, "setall") == 0)
    {
        for (unsigned i = 0; i < count; ++i)
        {
            if (!ParsePidValue(TakeField(&fields), i, &values[i]))
            {
                error = "value";
                break;
            }
        }
        if (error == NULL && fields != NULL)
        {
            error = "fields";
        }
        if (error == NULL)
        {
            uint32_t primask = __get_PRIMASK();
            /* 整组通过检查后一次提交，避免控制中断读到一半旧值、一半新值。 */
            __disable_irq();
            for (unsigned i = 0; i < count; ++i)
            {
                *pidParameters[i].parameter = values[i];
            }
            __set_PRIMASK(primask);
        }
    }
    else if ((strcmp(action, "get") != 0 && strcmp(action, "getall") != 0) || fields != NULL)
    {
        error = "command";
    }

    if (error != NULL)
    {
        length = snprintf(pidReply, sizeof(pidReply), "[pid,error,%lu,%s]", id, error);
    }
    else
    {
        length = snprintf(pidReply, sizeof(pidReply), "[pid,ok,%lu", id);
        for (unsigned i = 0; i < count; ++i)
        {
            if (length < 0 || (size_t)length >= sizeof(pidReply))
            {
                return;
            }
            size_t remaining = sizeof(pidReply) - (size_t)length;
            int written = snprintf(pidReply + length, remaining, ",%.9g", (double)*pidParameters[i].parameter);
            if (written < 0 || (size_t)written >= remaining)
            {
                return;
            }
            length += written;
        }
        if ((size_t)length + 1U >= sizeof(pidReply))
        {
            return;
        }
        pidReply[length++] = ']';
    }
    if (length > 0 && (size_t)length < sizeof(pidReply))
    {
        HAL_UART_Transmit_IT(&huart2, (uint8_t *)pidReply, (uint16_t)length);
    }
}

static void SetJoystick(char *fields)
{
    int8_t axes[4];
    for (unsigned i = 0; i < sizeof(axes); ++i)
    {
        char *field = TakeField(&fields);
        char *end;
        long value;
        if (field == NULL)
        {
            return;
        }
        value = strtol(field, &end, 10);
        if (end == field || *end != '\0' || value < -128 || value > 127)
        {
            return;
        }
        axes[i] = (int8_t)value;
    }
    if (fields == NULL)
    {
        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        /* 摇杆字段为 LH、LV、RH、RV。LV 控制速度，RH 控制转向，两个目标一起提交。 */
        SpeedPID.Target = axes[1] / 25.0f;
        TurnPID.Target = axes[2] / 25.0f;
        lastJoystickTick = HAL_GetTick();
        joystickActive = true;
        __set_PRIMASK(primask);
    }
}

static void PollBluetooth(void)
{
    if (!packetReady)
    {
        return;
    }
    char *fields = rxPacket;
    char *tag = TakeField(&fields);
    if (strcmp(tag, "slider") == 0)
    {
        const char *name = TakeField(&fields);
        const char *value = TakeField(&fields);
        if (name != NULL && value != NULL && fields == NULL)
        {
            SetSlider(name, value);
        }
    }
    else if (strcmp(tag, "joystick") == 0)
    {
        SetJoystick(fields);
    }
    else if (strcmp(tag, "pid") == 0)
    {
        HandlePidRequest(fields);
    }
    packetReady = false;
}

/* 将文本转换为 6x8 字形写入 RAM 显存。page 对应屏幕上连续的 8 行像素。 */
static void DisplayPrintf(uint8_t x, uint8_t page, const char *format, ...)
{
    char text[23];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    for (const char *glyph = text; *glyph != '\0' && x <= OLED_WIDTH - 6; ++glyph, x += 6)
    {
        if (*glyph >= ' ' && *glyph <= '~')
        {
            memcpy(&displayBuffer[page][x], OLED_F6x8[*glyph - ' '], 6);
        }
    }
}

static void DrawDisplay(void)
{
    PID_t angleView;
    PID_t speedView;
    PID_t turnView;
    float currentAngle;
    float average;
    float difference;
    int gyro;
    bool valid;
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    /* 在临界区内复制同一时刻的控制数据，退出临界区后再格式化和刷屏。 */
    angleView = AnglePID;
    speedView = SpeedPID;
    turnView = TurnPID;
    currentAngle = angle;
    average = aveSpeed;
    difference = difSpeed;
    gyro = (int)gyroY;
    valid = imuValid;
    __set_PRIMASK(primask);

    memset(displayBuffer, 0, sizeof(displayBuffer));
    if (!valid)
    {
        DisplayPrintf(0, 0, "MPU6050 READ ERROR");
        return;
    }

    DisplayPrintf(0, 0, "  Angle");
    DisplayPrintf(0, 1, "P:%05.2f", angleView.Kp);
    DisplayPrintf(0, 2, "I:%05.2f", angleView.Ki);
    DisplayPrintf(0, 3, "D:%05.2f", angleView.Kd);
    DisplayPrintf(0, 4, "T:%+05.1f", angleView.Target);
    DisplayPrintf(0, 5, "A:%+05.1f", currentAngle);
    DisplayPrintf(0, 6, "O:%+05.0f", angleView.Out);
    DisplayPrintf(0, 7, "GY:%+05d", gyro);
    DisplayPrintf(56, 7, "Offset:%02.0f", angleView.OutOffset);
    DisplayPrintf(50, 0, "Speed");
    DisplayPrintf(50, 1, "%05.2f", speedView.Kp);
    DisplayPrintf(50, 2, "%05.2f", speedView.Ki);
    DisplayPrintf(50, 3, "%05.2f", speedView.Kd);
    DisplayPrintf(50, 4, "%+05.1f", speedView.Target);
    DisplayPrintf(50, 5, "%+05.1f", average);
    DisplayPrintf(50, 6, "%+05.0f", speedView.Out);
    DisplayPrintf(88, 0, "Turn");
    DisplayPrintf(88, 1, "%05.2f", turnView.Kp);
    DisplayPrintf(88, 2, "%05.2f", turnView.Ki);
    DisplayPrintf(88, 3, "%05.2f", turnView.Kd);
    DisplayPrintf(88, 4, "%+05.1f", turnView.Target);
    DisplayPrintf(88, 5, "%+05.1f", difference);
    DisplayPrintf(88, 6, "%+05.0f", turnView.Out);
}

HAL_StatusTypeDef Balance_Start(void)
{
    if (HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL) != HAL_OK ||
        HAL_TIM_Encoder_Start(&htim4, TIM_CHANNEL_ALL) != HAL_OK ||
        HAL_UART_Receive_IT(&huart2, &rxByte, 1) != HAL_OK)
    {
        return HAL_ERROR;
    }
    /* 记录编码器起点，清除初始化留下的 TIM1 更新标志，然后开启任务调度。 */
    lastLeftCount = (uint16_t)__HAL_TIM_GET_COUNTER(&htim3);
    lastRightCount = (uint16_t)__HAL_TIM_GET_COUNTER(&htim4);
    __HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);
    return HAL_TIM_Base_Start_IT(&htim1);
}

void Balance_Poll(void)
{
    PollBluetooth();
    /* 一帧共 8 页，先生成完整快照，再每轮发送一页。蓝牙可以在两页之间得到处理。 */
    if (displayPage == 0)
    {
        DrawDisplay();
    }
    OLED_WritePage(displayPage, displayBuffer[displayPage]);
    displayPage = (displayPage + 1U) % OLED_PAGES;
}
