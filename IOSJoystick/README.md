# 平衡车遥控 iOS 版

iPhone 用 SwiftUI 和 CoreBluetooth 直接连接车上的 BLE 串口模块。左杆上下控制前后，右杆左右控制转向。松手和点「回中」会将指令归零，切后台会先尝试回中再断开。若链路已断，带失联保护的 STM32 固件会在最后一帧后的 500 ms 超时后清零目标。PB1 负责启停直立闭环。

倒车时，右杆左右对应车尾方向。左杆下拉加右杆向左，车尾向左后方倒。右杆向右时，车尾向右后方倒。

## 车端连接

现有 HC-05 使用经典蓝牙 SPP。iOS 版使用 BLE GATT 串口，车端需要换用 BLE UART 透传模块。例如提供 `FFE0/FFE1` 的 HM-10 透传模块，或运行 UART 透传固件且提供 Nordic UART Service 的模块。安卓版本同时支持 HC-05 和这两种 BLE 串口。 [Apple Core Bluetooth](https://developer.apple.com/documentation/corebluetooth/) · [Apple External Accessory](https://developer.apple.com/documentation/externalaccessory/) · [Nordic UART Service](https://nrfconnectdocs.nordicsemi.com/ncs/latest/nrf/libraries/bluetooth/services/nus.html)

- 模块 TXD → STM32 `PA3`，模块 RXD ← `PA2`，两边 `GND` 共地。
- BLE 模块的硬件 UART 设为 `9600 8N1` 和透传模式，供电接法按实际模块标注。
- 上位机、安卓或 iPhone 每次只用一个连接操作小车。先扶稳小车并调低限幅，再按 PB1 使能。

## 安装到 iPhone

1. 在 Mac 上获取仓库源码，用 Xcode 打开 `BalanceCarJoystick.xcodeproj`。
2. 在目标 **BalanceCarJoystick → Signing & Capabilities** 选择自己的 Team，连接运行 iOS 15 或更新系统的 iPhone，在 Xcode 选中真机并点 Run。若提示开启开发者模式，按 iPhone 上的系统提示完成。 [Xcode 真机安装](https://developer.apple.com/documentation/Xcode/running-your-app-on-simulated-or-physical-devices)
3. 打开应用并授予蓝牙权限，点「扫描 BLE」，选中小车的模块。显示「已连接」后即可操作摇杆。

应用使用已有的 ASCII 帧 `[joystick,0,LV,RH,0]`。BLE 按最多 20 字节分块，车端串口把这些字节拼成完整指令。项目源码可用 Xcode 构建与签名。
