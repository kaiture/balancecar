# 江协平衡车 HAL 移植代码讲解

本工程将江协科技《06-平衡车程序优化》的应用逻辑移植到了 STM32F103C8T6 HAL 工程。读代码时可以从 `main()` 追到 TIM1 中断，再看 `UpdateAngle()` 怎样把一帧 MPU6050 数据变成左右电机的 PWM。速度环和转向环每 50 ms 更新一次，分别向直立环提供目标角度，向电机分配提供左右差动量。

## 上电与启动

`main()` 先初始化 HAL、72 MHz 系统时钟、GPIO、TIM1～TIM4 和两个串口，然后初始化电机驱动、OLED 和 MPU6050。MPU6050 初始化成功后，`Balance_Start()` 启动 TIM3/TIM4 编码器计数、挂起 USART2 的单字节中断接收，最后启动 TIM1 更新中断。

主循环持续调用 `Balance_Poll()`，负责解析完整蓝牙包和分批刷新 OLED。上电时 `runFlag` 为零，程序仍采集姿态和轮速，电机处于待机。 [main.c](Core/Src/main.c) · [balance_app.c](Module/balance_app.c)

## TIM1 任务调度

TIM1 的输入时钟为 72 MHz，预分频寄存器为 71，自动重装寄存器为 999。更新频率为 `72 MHz ÷ (71 + 1) ÷ (999 + 1) = 1 kHz`，也就是每 1 ms 进入一次更新中断。中断从 `TIM1_UP_IRQHandler()` 进入 HAL 的 `HAL_TIM_IRQHandler()`，再调用应用层的 `HAL_TIM_PeriodElapsedCallback()`。

| 周期 | 执行位置 | 工作 |
| --- | --- | --- |
| 10 ms | `UpdateAngle()` | 读 MPU6050、融合角度、检查倾角、更新直立环和电机 PWM |
| 20 ms | `ScanKeys()` | 读取按键状态，在 PB1 释放沿切换启停 |
| 50 ms | `UpdateSpeedAndTurn()` | 读取编码器增量、更新速度环和转向环 |
| 持续轮询 | `Balance_Poll()` | 解析蓝牙协议，每次发送一页 OLED 显存 |

同一毫秒有多个任务到期时，回调按按键、角度、速度与转向的顺序执行。比如在第 50 ms，直立环先算，再由速度环和转向环更新目标角度与差动量，新值从下一次直立环更新开始使用。 [tim.c](Core/Src/tim.c) · [stm32f1xx_it.c](Core/Src/stm32f1xx_it.c) · [balance_app.c](Module/balance_app.c)

## MPU6050 怎样得到俯仰角

IMU 通过 PB10/PB11 软件 I²C 通信。初始化时探测 `0x68` 和 `0x69`，核对器件 ID，写入并读回采样率、滤波和量程配置。原版配置值为 `SMPLRT_DIV = 0x07`、`CONFIG = 0x00`，陀螺仪量程为 ±2000°/s，加速度计量程为 ±16 g。

`MPU6050_ReadRaw()` 从 `0x3B` 连读 14 字节，再把高低字节合成有符号的 16 位数据。平衡计算用到加速度 X、Z 轴和陀螺仪 Y 轴。公式保留了原版陀螺 Y 轴的固定零偏 `16` 个原始计数，以及可通过蓝牙调整的机械平衡位置修正，默认 `angleTrimDeg = -0.5f`。

```text
gyroY     = 原始 GY − 16
加速度角  = −atan2(AX, AZ) × 180 / π + angleTrimDeg
陀螺预测角 = 上一帧融合角 + gyroY / 32768 × 2000 × 0.01 s
融合角    = 0.01 × 加速度角 + 0.99 × 陀螺预测角
```

陀螺积分负责快速跟踪车身转动，加速度角逐步校正积分漂移。举例说，`AX = 0`、`AZ > 0`、原始 `GY = 16` 时，加速度角为 `−0.5°`，修正后的陀螺角速度为零。若上一帧融合角为 `0°`，本帧结果就是 `−0.005°`。 [bsp_mpu6050.c](Module/bsp_mpu6050.c) · [bsp_mpu6050.h](Module/bsp_mpu6050.h) · [UpdateAngle 所在文件](Module/balance_app.c)

## 三环 PID 怎样产生电机指令

```mermaid
flowchart LR
    J["蓝牙摇杆 LV"] --> S["速度环"]
    E["TIM3 和 TIM4 编码器"] -->|"平均轮速"| S
    E -->|"左右轮速差"| T["转向环"]
    R["蓝牙摇杆 RH"] --> T
    S -->|"目标俯仰角"| A["直立环"]
    I["MPU6050 融合角"] -->|"实际俯仰角"| A
    A -->|"平均 PWM"| M["左右轮 PWM 合成"]
    T -->|"差动 PWM"| M
    M --> P["TIM2 和 TB6612"]
```

| 控制环 | 实际值 | 输出 | 当前默认 Kp / Ki / Kd |
| --- | --- | --- | --- |
| 直立环 | MPU6050 融合角 | `AnglePID.Out` 取负得到平均 PWM | 4 / 0 / 5 |
| 速度环 | 左右轮速度的平均值 | `SpeedPID.Out` 取负写入 `AnglePID.Target`，范围 ±20° | 6 / 0.03 / 0 |
| 转向环 | 左轮速度减右轮速度 | `TurnPID.Out` 取负作为差动 PWM，范围 ±50 | 4 / 3 / 0 |

三个环共用 `PID_Update()`。误差等于目标值减实际值。积分按调用次数累加并限幅，微分项使用实际值的变化 `−Kd × (Actual − Actual1)`。因此，修改目标值本身不会直接引起微分项跳变。直立环在非零 PID 输出上再加减 `3` 个 PWM 单位作为偏置，然后限幅到 ±100。由于公式没有显式乘除采样周期，调度周期也是这套 PID 参数的一部分。

TIM3/TIM4 的计数从上次值作差，按 16 位有符号增量处理回绕。每轮按当前源码公式 `计数增量 ÷ 44 ÷ 0.05 ÷ 9.6` 计算速度，右轮增量取负。最终先把平均和差动 PWM 转成整数，再算 `左轮 = 平均 PWM + 差动 PWM / 2`、`右轮 = 平均 PWM − 差动 PWM / 2`，两轮各自限幅到 ±100。默认转向环已设置比例和积分增益，可在实际装车后通过蓝牙调参。 [PID.c](Module/PID.c) · [balance_app.c](Module/balance_app.c) · [bsp_motor.c](Module/bsp_motor.c)

## 按键、蓝牙和 OLED

PB1 是启停键。程序每 20 ms 读取一次按键，检测到 PB1 松开时，若 IMU 数据有效且当前估计角度在 ±50° 内，就清空三个 PID 的运行状态并启动平衡。运行中再次按下并松开 PB1 会退出平衡。PC13 板载 LED 低电平点亮，用来指示正在平衡。PB0、PA5、PA4 也参与按键扫描，当前应用只处理 PB1 的启停事件。

蓝牙用 USART2，配置为 `9600 8N1`。接收中断逐字节收集方括号包，主循环检查字段并更新目标或参数。连续 500 ms 未收到有效摇杆帧时，在下次 50 ms 速度环更新时将速度和转向目标归零。

| 指令示例 | 结果 |
| --- | --- |
| `[slider,AngleKp,5.5]` | 把直立环的 `Kp` 改为 5.5 |
| `[slider,Offset,4]` | 把直立环的 PWM 偏置改为 4 |
| `[pid,getall,1]` | 读取三环增益、PWM 偏置和平衡位置修正 |
| `[joystick,0,100,-50,0]` | 按 `LH,LV,RH,RV` 顺序读取摇杆，把速度目标设为 4、转向目标设为 −2 |

OLED 采用原版 Angle、Speed、Turn 三栏布局。主循环短暂屏蔽中断复制一份一致的控制数据，再格式化到 128×64 显存缓冲，逐页通过 PB8/PB9 写屏。屏幕上的 `T`、`A`、`O` 分别表示目标值、实际值和 PID 输出。 [balance_app.c](Module/balance_app.c) · [usart.c](Core/Src/usart.c) · [bsp_oled.c](Module/bsp_oled.c)

## 故障保护与调试变量

| 条件 | 程序行为 |
| --- | --- |
| 电机驱动或 MPU6050 初始化失败 | 保持待机，屏幕留在 Balance Car 开机画面 |
| 运行中 IMU 读取失败或三轴加速度全零 | 清除 `runFlag`，立即调用 `Motor_Stop()` 切到滑行。数据恢复后等待 PB1 再次启动 |
| 估计角度绝对值大于 50° | 清除 `runFlag`，对两轮下发零 PWM，按原版驱动逻辑短刹 |
| TIM1 回调结束前出现下一次更新事件 | 置位 `TimerErrorFlag` 作为超期记录。该标志供调试看，代码不凭它直接停机 |

在 Keil 中可同时观察 `angle`、`gyroY`、`aveSpeed`、`difSpeed` 和三个 PID 的 `Target`、`Actual`、`Out`。`TimerCount` 是回调结束时读到的 TIM1 当前计数，可结合 `TimerErrorFlag` 判断是否跨过了 1 ms 更新边界。 [main.c](Core/Src/main.c) · [balance_app.c](Module/balance_app.c) · [bsp_motor.c](Module/bsp_motor.c)

## 外设与引脚对照

| 模块 | 外设或引脚 |
| --- | --- |
| MPU6050 软件 I²C | SCL PB10，SDA PB11 |
| OLED 软件 I²C | SCL PB8，SDA PB9 |
| 左右电机 PWM | TIM2 CH1 PA0、CH2 PA1，20 kHz |
| 左右电机方向 | 左 PB12/PB13，右 PB14/PB15 |
| 左右编码器 | 左 TIM3 PA6/PA7，右 TIM4 PB6/PB7 |
| 蓝牙 USART2 | TX PA2，RX PA3，9600 8N1 |
| 调试 USART1 | TX PA9，RX PA10，9600 8N1 |
| 启停键与运行灯 | PB1、PC13 |

[tim.c](Core/Src/tim.c) · [gpio.c](Core/Src/gpio.c) · [usart.c](Core/Src/usart.c) · [bsp_motor.h](Module/bsp_motor.h)
