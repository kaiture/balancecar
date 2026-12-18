# STM32 两轮自平衡车（HAL 版）

基于 STM32F103C8T6 和江协科技《平衡车入门教程》的两轮自平衡控制工程。当前主分支为 HAL 移植后的工程，包含姿态融合、三环 PID、双路电机控制、编码器测速、OLED 显示、蓝牙遥控及上位机在线调参。

[标准外设库版本（历史分支）](https://github.com/kaiture/balancecar/tree/legacy/stdperiph) · [江协原教程](https://jiangxiekeji.com/tutorial/phc.html)

## 快速开始

1. 在 Windows 安装 Keil MDK、Arm Compiler 5.06 update 7（build 960）和 Keil STM32F1xx_DFP 2.4.0。
2. 打开 [MDK-ARM/balance car.uvprojx](MDK-ARM/balance%20car.uvprojx)，确认目标器件 STM32F103C8，执行 **Rebuild all target files**。项目已启用 HEX 导出，生成文件位于 MDK-ARM/balance car/balance car.hex。
3. 用 ST-LINK 的 SWDIO、SWCLK、GND 连接 PA13、PA14、GND。目标板按板卡要求供电并共地，烧录刚生成的 HEX 后复位。
4. 架空车轮，等待 OLED 显示 Angle、Speed、Turn 三栏，静止核对角度和陀螺零偏，再手转车轮核对方向。扶稳处于机械平衡位置的车身，点按并松开 PB1 启动或停止闭环。

CubeMX 配置文件为 [balance car.ioc](balance%20car.ioc)，项目使用 STM32CubeMX 6.18.1 和 STM32Cube FW_F1 V1.8.7。修改配置后重新生成代码时，检查应用源码是否仍包含在 Keil 工程中。

## 硬件与接线

| 模块 | STM32 引脚或电源 |
| --- | --- |
| MPU6050 姿态采集 | PB10 SCL、PB11 SDA，探测 0x68 / 0x69 |
| SSD1306 OLED | PB8 SCL、PB9 SDA |
| TB6612FNG 电机驱动 | PA0 PWMA、PA1 PWMB，PB12/PB13 AIN1/AIN2，PB14/PB15 BIN1/BIN2 |
| 左编码器 | PA6、PA7（TIM3） |
| 右编码器 | PB6、PB7（TIM4） |
| 蓝牙透传模块 | RXD ← PA2、TXD → PA3、GND 共地，9600 8N1 |
| 调试串口 | PA9 TX、PA10 RX，9600 8N1 |
| 按键与状态灯 | PB1 启停，PC13 LED |

TB6612 的 VCC 和 STBY 使用 3.3 V，VM 接与电机及驱动器额定能力匹配的电机电源。逻辑与电机电源共地。两套软件 I²C 各自上拉至 3.3 V。江协控制板的 V1.0/V2.0 原理图可从 [官方资料包](https://jiangxiekeji.com/download.html) 的“原理图等文档”目录获取。

## 控制系统

TIM1 以 1 ms 为节拍，10 ms 更新姿态和直立环，20 ms 扫描按键，50 ms 更新编码器速度、速度环与转向环。主循环解析蓝牙包并逐页刷新 OLED。

| 控制环 | Kp | Ki | Kd | 输出 |
| --- | ---: | ---: | ---: | --- |
| 直立 | 4.0 | 0 | 5.0 | ±100 PWM，取负作为平均 PWM |
| 速度 | 6.0 | 0.03 | 0 | ±20°，输出取负设置直立环目标角 |
| 转向 | 4.0 | 3.0 | 0 | ±50，输出取负作为差动 PWM |

上述数值为当前源码默认值。零偏补偿采用 GY − 16，机械平衡位置修正默认 −0.5°，可通过蓝牙实时调整。编码器换算采用 44 计数、50 ms 周期和 9.6 减速比，右编码器读数取负。实车装配方向与校准参数以调试结果为准。

- [应用控制与协议](Module/balance_app.c)
- [PID 实现](Module/PID.c)
- [电机驱动及方向配置](Module/bsp_motor.h)
- [功能拆解文档](江协平衡车系统功能拆解文档.md)
- [HAL 代码讲解](江协平衡车HAL移植代码讲解.md)

## 遥控与调参源码

| 平台 | 项目 | 通信 |
| --- | --- | --- |
| Android | [AndroidJoystick](AndroidJoystick/README.md) | 经典蓝牙 SPP、BLE UART |
| iOS | [IOSJoystick](IOSJoystick/README.md) | BLE UART |
| Windows | [PidTuner](PidTuner/README.md) | 经典蓝牙 SPP、COM 串口，支持三环 PID 与平衡位置回读和写入 |

车端接收 ASCII 方括号帧，例如 [joystick,0,LV,RH,0]。速度和转向目标分别由 LV / 25、RH / 25 计算。连续 500 ms 未收到有效摇杆帧后，在下一次速度环更新时归零。PB1 负责闭环启停。PID 参数写入 RAM，永久保存需修改 Module/balance_app.c 中对应初值并重新编译。

## 目录

- Core 与 Module 保存固件应用和 CubeMX 生成的源码。
- Drivers 保存构建所需的 STM32F1 HAL 和 CMSIS 设备支持文件及原有许可。
- MDK-ARM 保存 Keil 工程、启动汇编和调试配置。
- AndroidJoystick、IOSJoystick 和 PidTuner 保存配套应用源码与构建说明。

## 验证记录

Keil ARMCC 5.06 update 7 完整重建通过，0 错误、0 警告，生成的 Intel HEX 校验通过。Windows 调参上位机和 Android 遥控器也已从仓库源码成功构建，Android APK 签名验证通过。iOS 工程需在 macOS/Xcode 中构建。烧录、实车平衡和手机连接需在实际硬件上验证。

本项目基于江协科技教程及 STMicroelectronics/Arm 提供的 HAL、CMSIS 代码。第三方使用条款随原文件保留，项目整体授权范围以权利人说明为准。
