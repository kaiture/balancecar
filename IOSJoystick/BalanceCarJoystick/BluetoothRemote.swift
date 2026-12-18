import Combine
import CoreBluetooth
import Foundation

final class BluetoothRemote: NSObject, ObservableObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    struct Device: Identifiable {
        let peripheral: CBPeripheral
        let name: String
        let advertisesUART: Bool
        var id: UUID { peripheral.identifier }
    }

    private static let uartServices: [CBUUID: CBUUID] = [
        CBUUID(string: "FFE0"): CBUUID(string: "FFE1"),
        CBUUID(string: "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"): CBUUID(string: "6E400002-B5A3-F393-E0A9-E50E24DCCA9E")
    ]

    @Published private(set) var devices: [Device] = []
    @Published private(set) var status = "蓝牙初始化中…"
    @Published private(set) var scanning = false
    @Published private(set) var ready = false
    @Published private(set) var hasConnection = false
    @Published private(set) var speedPosition = 0.0
    @Published private(set) var turnPosition = 0.0
    @Published private(set) var inputReset = 0
    @Published var percent = 40.0

    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var writable: CBCharacteristic?
    private var writeType: CBCharacteristicWriteType = .withResponse
    private var servicesToCheck = 0
    private var closing = false
    private var awaitingWrite = false
    private var pending: Data?
    private var offset = 0
    private var heartbeat: Timer?
    private var deadline: DispatchWorkItem?

    var speed: Int { JoystickProtocol.axis(speedPosition, limit: limit) }
    var turn: Int { JoystickProtocol.turnAxis(turnPosition, limit: limit, speed: speed) }
    private var limit: Int { Int((127 * percent / 100).rounded()) }

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: nil)
    }

    func scan() {
        guard central.state == .poweredOn, !hasConnection else { return }
        devices = []
        status = "正在扫描 BLE 设备…"
        scanning = true
        // Some transparent UART modules omit the service UUID from advertisements.
        central.scanForPeripherals(withServices: nil, options: nil)
        scheduleDeadline(seconds: 7) { [weak self] in self?.stopScan() }
    }

    func stopScan() {
        guard scanning else { return }
        cancelDeadline()
        central.stopScan()
        scanning = false
        status = devices.isEmpty ? "未发现设备，请确认 BLE 串口模块已上电" : "选择小车的 BLE 串口模块"
    }

    func connect(_ device: Device) {
        guard central.state == .poweredOn, !hasConnection else { return }
        stopScan()
        peripheral = device.peripheral
        device.peripheral.delegate = self
        hasConnection = true
        status = "正在连接 \(device.name)…"
        central.connect(device.peripheral, options: nil)
        scheduleDeadline(seconds: 12) { [weak self] in self?.finish("连接超时，请检查模块是否被占用") }
    }

    func setPosition(_ position: Double, vertical: Bool, released: Bool, generation: Int) {
        guard ready, generation == inputReset else { return }
        if vertical { speedPosition = position } else { turnPosition = position }
        if released { queueFrame() }
    }

    func neutral() {
        clearInput()
        if ready { queueFrame() }
    }

    func suspend() {
        stopScan()
        disconnect()
    }

    func disconnect() {
        guard hasConnection, !closing else { return }
        guard ready else { finish("未连接"); return }
        closing = true
        ready = false
        heartbeat?.invalidate()
        heartbeat = nil
        status = "正在断开…"
        clearInput()
        scheduleDeadline(seconds: 0.45) { [weak self] in self?.finish("未连接") }
        queueFrame()
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn: status = "未连接"
        case .poweredOff: finish("请开启 iPhone 蓝牙")
        case .unauthorized: finish("请在系统设置中允许本应用使用蓝牙")
        case .unsupported: finish("此设备不支持蓝牙遥控")
        default: finish("蓝牙暂不可用")
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard scanning, (advertisementData[CBAdvertisementDataIsConnectable] as? NSNumber)?.boolValue != false else { return }
        let name = (advertisementData[CBAdvertisementDataLocalNameKey] as? String) ?? peripheral.name ?? "未命名设备"
        let services = advertisementData[CBAdvertisementDataServiceUUIDsKey] as? [CBUUID] ?? []
        let device = Device(peripheral: peripheral, name: name, advertisesUART: services.contains { Self.uartServices[$0] != nil })
        if let index = devices.firstIndex(where: { $0.id == device.id }) { devices[index] = device }
        else { devices.append(device) }
        devices.sort {
            if $0.advertisesUART != $1.advertisesUART { return $0.advertisesUART }
            return $0.name.localizedStandardCompare($1.name) == .orderedAscending
        }
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        guard self.peripheral === peripheral, !closing else { return }
        status = "查找 BLE 串口服务…"
        peripheral.discoverServices(Array(Self.uartServices.keys))
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        guard self.peripheral === peripheral else { return }
        finish("连接失败，请检查 BLE 模块")
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        guard self.peripheral === peripheral else { return }
        finish(closing ? "未连接" : "蓝牙已断开，车端会自动回中")
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard self.peripheral === peripheral, !closing else { return }
        let services = peripheral.services?.filter { Self.uartServices[$0.uuid] != nil } ?? []
        guard error == nil, !services.isEmpty else { finish("设备没有 NUS 或 FFE0 BLE 串口服务"); return }
        servicesToCheck = services.count
        for service in services {
            if let id = Self.uartServices[service.uuid] { peripheral.discoverCharacteristics([id], for: service) }
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard self.peripheral === peripheral, writable == nil, !closing else { return }
        servicesToCheck -= 1
        let target = service.characteristics?.first {
            $0.uuid == Self.uartServices[service.uuid] &&
                ($0.properties.contains(.write) || $0.properties.contains(.writeWithoutResponse))
        }
        if error == nil, let target = target {
            cancelDeadline()
            writable = target
            writeType = target.properties.contains(.write) ? .withResponse : .withoutResponse
            ready = true
            status = "已连接 · \(peripheral.name ?? "BLE 串口")"
            queueFrame()
            if ready {
                let timer = Timer(timeInterval: 0.06, repeats: true) { [weak self] _ in self?.tick() }
                heartbeat = timer
                RunLoop.main.add(timer, forMode: .common)
            }
        } else if servicesToCheck == 0 {
            finish("BLE 串口服务没有可写特征")
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard self.peripheral === peripheral, writable === characteristic, awaitingWrite else { return }
        awaitingWrite = false
        if !closing { cancelDeadline() }
        if error != nil { finish("BLE 串口写入失败"); return }
        flush()
    }

    func peripheralIsReady(toSendWriteWithoutResponse peripheral: CBPeripheral) {
        guard self.peripheral === peripheral else { return }
        flush()
    }

    private func tick() {
        if ready && pending == nil && !awaitingWrite { queueFrame() }
    }

    private func queueFrame() {
        // The STM32 discards partial input as soon as it receives the next '['.
        pending = JoystickProtocol.frame(speed: speed, turn: turn)
        offset = 0
        flush()
    }

    private func flush() {
        guard let peripheral = peripheral, let writable = writable else { return }
        let chunkLimit = min(20, peripheral.maximumWriteValueLength(for: writeType))
        guard chunkLimit > 0 else { finish("BLE 写入长度无效"); return }
        while !awaitingWrite, let frame = pending {
            if writeType == .withoutResponse {
                if !peripheral.canSendWriteWithoutResponse {
                    if !closing && deadline == nil {
                        scheduleDeadline(seconds: 0.35) { [weak self] in self?.finish("BLE 串口写入超时") }
                    }
                    return
                }
                if !closing { cancelDeadline() }
            }
            let end = min(offset + chunkLimit, frame.count)
            let data = frame.subdata(in: offset..<end)
            offset = end
            if end == frame.count { pending = nil }
            if writeType == .withResponse {
                awaitingWrite = true
                if !closing { scheduleDeadline(seconds: 0.35) { [weak self] in self?.finish("BLE 串口写入超时") } }
            }
            peripheral.writeValue(data, for: writable, type: writeType)
        }
        if closing && pending == nil && !awaitingWrite {
            // Leave time for an unacknowledged neutral write to reach the peripheral.
            if writeType == .withoutResponse {
                scheduleDeadline(seconds: 0.12) { [weak self] in self?.finish("未连接") }
            } else { finish("未连接") }
        }
    }

    private func clearInput() {
        inputReset += 1
        speedPosition = 0
        turnPosition = 0
    }

    private func finish(_ message: String) {
        cancelDeadline()
        if scanning { central.stopScan() }
        scanning = false
        heartbeat?.invalidate()
        heartbeat = nil
        let session = peripheral
        peripheral = nil
        writable = nil
        pending = nil
        awaitingWrite = false
        closing = false
        ready = false
        hasConnection = false
        clearInput()
        status = message
        if let session = session, session.state != .disconnected { central.cancelPeripheralConnection(session) }
    }

    private func scheduleDeadline(seconds: Double, _ action: @escaping () -> Void) {
        cancelDeadline()
        let work = DispatchWorkItem(block: action)
        deadline = work
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds, execute: work)
    }

    private func cancelDeadline() {
        deadline?.cancel()
        deadline = nil
    }
}
