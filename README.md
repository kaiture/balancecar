# STM32 两轮自平衡车与跨平台遥控调参系统

基于 **STM32F103C8T6（HAL 库）** 的两轮自平衡控制工程，配套 **Windows 在线 PID 调参上位机（C#）**、**Android 摇杆遥控（Java）** 与 **iOS 摇杆遥控（SwiftUI）**。系统完整实现了姿态融合、三环串级 PID 控制、正交编码器测速、OLED 状态显示、蓝牙/串口双向通信协议以及多重安全保护机制。

> **核心特性**：1 ms 确定性分层调度 · 互补滤波姿态解算 · 直立/速度/转向三环串级 PID（微分先行 + 死区补偿） · `[pid,...]` / `[joystick,...]` 自定义 ASCII 协议 · 500 ms 失联自动归零 · 三端配套控制软件

- 固件历史分支：[标准外设库版本 (`legacy/stdperiph`)](https://github.com/kaiture/balancecar/tree/legacy/stdperiph)
- 配套客户端：[Windows 调参上位机 (`PidTuner`)](PidTuner/README.md) · [Android 遥控端 (`AndroidJoystick`)](AndroidJoystick/README.md) · [iOS 遥控端 (`IOSJoystick`)](IOSJoystick/README.md)

---

## 系统架构

```mermaid
flowchart LR
  IMU["MPU6050<br/>软件 I²C (PB10/PB11)"] --> EST["互补滤波解算<br/>10 ms"]
  ENC["双路正交编码器<br/>TIM3 / TIM4 (50 ms)"] --> SPD["速度/转向环 PID<br/>50 ms"]
  SPD -->|"目标倾角"| ANG["直立环 PID<br/>10 ms"]
  EST -->|"俯仰角"| ANG
  ANG -->|"平均 PWM + 差动 PWM"| DRV["TB6612FNG<br/>TIM2 20 kHz PWM"]
  BT["HC-05 / BLE 透传<br/>USART2 (9600 8N1)"] <-->|"ASCII 协议"| PROTO["协议解析 / 500 ms 失联保护<br/>主循环 + 速度环"]
  PROTO <--> SPD
  PROTO <--> OLED["SSD1306 OLED<br/>软件 I²C (PB8/PB9)"]
```

### 核心工程亮点

1. **确定性多周期控制调度**：`TIM1` 以 1 ms 节拍驱动分层任务——`10 ms` 更新姿态解算与直立环、`20 ms` 扫描启停按键、`50 ms` 读取编码器速度并更新速度/转向环；回调结束前通过 `TimerErrorFlag` 检测中断是否超期，主循环独立处理通信包解析与 OLED 分页刷新，防止显示耗时阻塞控制环。
2. **三环串级 PID 与抗冲击设计**：采用直立环 + 速度环 + 转向环串级控制。`PID_Update()` 实现**积分限幅**、**输出死区补偿**（`OutOffset`）与**微分先行**（使用实测值差分 `Actual - Actual1` 代替误差差分，避免目标值阶跃引发微分冲击）。
3. **互补滤波与在线零点校准**：读取 MPU6050 原始六轴数据（自动探测 `0x68/0x69` 地址），以 99% 陀螺积分 + 1% 加速度计倾角融合俯仰角，并支持通过蓝牙实时微调机械平衡点（`angleTrimDeg`，范围 `±20°`）。
4. **自定义双向 ASCII 协议**：采用方括号帧格式（如 `[pid,getall,3]`、`[pid,setall,...]`、`[joystick,0,LV,RH,0]`），支持请求编号回传、参数合法性校验与整组原子更新，避免半包或脏参数写入控制环。
5. **多重运行安全保护**：
   - **IMU 异常保护**：I²C 读取失败或加速度三轴全零时立即关闭闭环并停机；
   - **倾角保护**：融合俯仰角超过 `±50°` 时自动撤销闭环使能；
   - **失联保护**：连续 `500 ms` 未收到有效摇杆帧时，在下一次速度环更新中自动将速度与转向目标归零。
6. **跨平台遥控与调参工具链**：同一套协议同时兼容 Windows（SPP / COM 串口）、Android（HC-05 SPP + BLE UART `FFE0/FFE1` / NUS）和 iOS（CoreBluetooth BLE UART 20 字节分包透传）。

---

## 硬件接线与外设分配

| 模块 | STM32 引脚 / 配置 | 说明 |
| --- | --- | --- |
| MPU6050 姿态传感器 | `PB10` SCL、`PB11` SDA | 软件 I²C（上拉 3.3 V），探测 `0x68 / 0x69` |
| SSD1306 OLED | `PB8` SCL、`PB9` SDA | 软件 I²C（上拉 3.3 V），显示 `Angle / Speed / Turn` |
| TB6612FNG 电机驱动 | `PA0` PWMA、`PA1` PWMB，`PB12/PB13` AIN1/AIN2，`PB14/PB15` BIN1/BIN2 | `TIM2` 20 kHz PWM；`VCC / STBY` 接 3.3 V，`VM` 接电机电源，共地 |
| 左轮正交编码器 | `PA6`、`PA7` | `TIM3` 编码器模式（16 位回绕差分） |
| 右轮正交编码器 | `PB6`、`PB7` | `TIM4` 编码器模式（源码读数取负） |
| 蓝牙透传模块 | `PA2` TX、`PA3` RX、GND | `USART2`，`9600 8N1` |
| 调试串口 | `PA9` TX、`PA10` RX | `USART1`，`9600 8N1` |
| 启停按键与状态灯 | `PB1` 按键、`PC13` LED | `PB1` 内部上拉，按下松开切换闭环；`PC13` 低电平点亮 |
| SWD 调试接口 | `PA13` SWDIO、`PA14` SWCLK | 连接 ST-LINK，与目标板共地 |

---

## 控制参数与通信协议

### 1. 默认三环 PID 参数

以下数值取自 [`Module/balance_app.c`](Module/balance_app.c) 当前默认初值（实际装车时可通过上位机在线微调）：

| 控制环 | 周期 | Kp | Ki | Kd | 输出限幅 | 作用 |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| **直立环 (`AnglePID`)** | 10 ms | `4.0` | `0` | `5.0` | `±100`（`OutOffset = 3.0`） | 取负作为双轮平均 PWM |
| **速度环 (`SpeedPID`)** | 50 ms | `6.0` | `0.03` | `0` | `±20°` | 取负作为直立环目标俯仰角 |
| **转向环 (`TurnPID`)** | 50 ms | `4.0` | `3.0` | `0` | `±50` | 取负作为双轮差动 PWM |

- 陀螺仪 Y 轴零偏补偿：`GY - 16`；机械平衡位置默认修正 `angleTrimDeg = -0.5°`。
- 编码器轮速换算采用 `44` 计数系数、`0.05 s` 测速周期与 `9.6` 减速比。

### 2. 串口 / 蓝牙 ASCII 协议

帧格式为无换行 ASCII 方括号报文，通信参数 `9600 8N1`：

| 用途 | 帧示例 | 说明 |
| --- | --- | --- |
| 摇杆遥控 | `[joystick,0,LV,RH,0]` | `LV / RH` 范围 `-127 ~ 127`，按 `÷25` 换算速度与转向目标；500 ms 超时归零 |
| 读取全部参数 | `[pid,getall,3]` | 返回三环 PID、`OutOffset` 与 `angleTrimDeg` |
| 写入全部参数 | `[pid,setall,4,4,0,5,6,0.03,0,4,3,0,3,-0.5]` | 校验通过后原子写入 RAM 并回包确认 |
| 兼容旧指令 | `[pid,get,1]` / `[pid,set,...]` | 保留 10 字段 PID 读写接口 |

> 蓝牙写入的参数保存在 RAM 中，断电后恢复固件默认值；确认最佳参数后写回 [`Module/balance_app.c`](Module/balance_app.c) 重新编译即可固化。

---

## 跨平台遥控与调参工具链

| 平台 | 目录 | 通信方式 | 核心功能 |
| --- | --- | --- | --- |
| **Windows** | [`PidTuner/`](PidTuner/README.md) | 经典蓝牙 SPP / COM 串口 | C#（.NET Framework）上位机，支持三环 PID、`OutOffset`、平衡位置读写及键盘遥控（`W/A/S/D`） |
| **Android** | [`AndroidJoystick/`](AndroidJoystick/README.md) | 经典蓝牙 SPP / BLE UART | 支持 HC-05、`FFE0/FFE1` 与 Nordic UART Service，约 60 ms 周期发送双摇杆帧 |
| **iOS** | [`IOSJoystick/`](IOSJoystick/README.md) | BLE UART (`CoreBluetooth`) | SwiftUI 客户端，支持 20 字节分包透传与切后台自动回中断连保护 |

---

## 快速构建与烧录

### STM32 固件（Keil MDK）

1. 环境要求：Windows、Keil MDK、Arm Compiler **5.06 update 7（build 960）**、`Keil.STM32F1xx_DFP.2.4.0`、STM32CubeMX 6.18.1（配置文件：[`balance car.ioc`](balance%20car.ioc)）。
2. 打开 [`MDK-ARM/balance car.uvprojx`](MDK-ARM/balance%20car.uvprojx)，确认目标芯片 `STM32F103C8`，执行 **Rebuild all target files**，生成 `MDK-ARM/balance car/balance car.hex`。
3. 连接 ST-LINK（`PA13` SWDIO、`PA14` SWCLK、`GND`）并确认目标板供电共地，烧录 HEX 后复位。
4. 架空车轮，确认 OLED 正常刷新 `Angle / Speed / Turn` 且手转车轮方向正确；扶稳车身于平衡位置后，点按并松开 `PB1` 启动或停止闭环。

### 配套客户端构建

- **Windows `PidTuner`**：进入 `PidTuner/` 目录运行 `powershell -ExecutionPolicy Bypass -File .\build.ps1`（使用系统 .NET Framework C# 编译器）。
- **Android `AndroidJoystick`**：准备 JDK 17+、Android SDK Platform 35 与 Build Tools 35.0.0，运行 `.\build.ps1 -SdkRoot '<SDK>' -JavaHome '<JDK>'`。
- **iOS `IOSJoystick`**：在 macOS 上使用 Xcode 打开 `IOSJoystick/BalanceCarJoystick.xcodeproj`，配置签名 Team 后真机运行（iOS 15+）。

---

## 目录结构

```text
balancecar/
├── Core/               # CubeMX 外设初始化、系统时钟与中断入口
├── Module/             # 应用控制与驱动（balance_app / PID / bsp_mpu6050 / bsp_attitude / bsp_motor / bsp_oled）
├── Drivers/            # STM32F1xx HAL 与 CMSIS 驱动库
├── MDK-ARM/            # Keil MDK 工程与启动文件
├── PidTuner/           # Windows C# 在线调参上位机与键盘遥控
├── AndroidJoystick/    # Android 蓝牙摇杆遥控端源码
├── IOSJoystick/        # iOS SwiftUI BLE 摇杆遥控端源码
└── balance car.ioc     # STM32CubeMX 配置文件
```

## 验证记录与说明

- **构建验证**：STM32 固件（Keil ARMCC 5.06 update 7）完整重建 **0 错误、0 警告**；Windows 调参上位机与 Android APK 签名构建通过；iOS 工程需在 macOS / Xcode 环境完成签名与真机部署。
- **第三方说明**：硬件引脚与基础框架设计参考公开教程；`Drivers/`（STMicroelectronics / Arm）与 `Module/jiangxie_font6x8.h`（6×8 OLED 字库）均保留其原有版权与许可声明。
