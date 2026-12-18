# 平衡车遥控

Android 6.0 及以上。应用支持 HC-05 经典蓝牙 SPP 和 BLE 串口透传，复用本工程 STM32F103C8 固件的摇杆协议。

## 安装和使用

1. 按照下方“重新构建”生成 `BalanceCarJoystick.apk`，在 Android 手机安装。
2. 使用 HC-05 时，先在系统蓝牙设置中配对，再在应用中点「连接蓝牙 → HC-05 · 经典蓝牙」。PIN 以模块设置为准，可以先试 `1234`。
3. 使用 BLE 串口时，在应用中点「连接蓝牙 → BLE 串口」，扫描 HM-10 等使用 `FFE0/FFE1` 的透传设备，或提供 Nordic UART Service 的透传设备。Android 12 及以上使用「附近设备」权限，旧版 Android 扫描 BLE 时需要位置权限。
4. 扶稳小车并点按 PB1 使能平衡闭环。左杆上下控制前进和后退，右杆左右控制转向。摇杆默认限幅 40%，松手或点「停车」会将相应目标归零，维持平衡闭环。PB1 负责关闭闭环。右杆转向使用小车固件中的转向环参数。

倒车时，右杆左右对应车尾方向。左杆下拉加右杆向左，车尾向左后方倒。右杆向右时，车尾向右后方倒。

## 接线和断连保护

| HC-05 | STM32 |
| --- | --- |
| TXD | PA3（USART2_RX） |
| RXD | PA2（USART2_TX） |
| GND | GND |

STM32 的 USART2 使用 `9600 8N1`。BLE 透传替换模块也使用相同的 UART 引脚和波特率。模块信号电平为 3.3 V，电源接法以裸模块或转接板的标注为准。 [HC-05 数据手册](https://dca.fee.unicamp.br/pub/docs/ea076/datasheet/Bluetooth_HC05.pdf) · [Nordic UART Service](https://nrfconnectdocs.nordicsemi.com/ncs/latest/nrf/libraries/bluetooth/services/nus.html)

本仓库 HAL 固件源码包含 500 ms 断连保护和默认转向环参数，从 Keil 工程生成当前版本 HEX。已调好转向环的车应使用包含其参数的固件。带断连保护的固件在连续 500 ms 未收到有效摇杆帧后，于下次 50 ms 速度环更新时把速度与转向目标归零。首次联调时扶稳车身，确认两个方向的响应及断开后的表现。

## 协议

连接后每约 60 ms 发送 ASCII 帧 `[joystick,0,LV,RH,0]`，两个轴的满量程为 −127 到 127。LV 正值对应左杆向上。LV 为零或正值时，RH 正值对应右杆向右。LV 小于零时，RH 符号反转。回中帧为 `[joystick,0,0,0,0]`。

## 重新构建

Windows 上准备 JDK 17 或更新版本、Android SDK Platform 35 和 Build Tools 35.0.0。在本目录运行下列命令，生成调试签名 APK。

```powershell
.\build.ps1 -SdkRoot 'C:\path\to\Android\Sdk' -JavaHome 'C:\path\to\jdk'
```

STM32 固件通过仓库的 [Keil 工程](../MDK-ARM/balance%20car.uvprojx) 在 Keil MDK 中构建。
