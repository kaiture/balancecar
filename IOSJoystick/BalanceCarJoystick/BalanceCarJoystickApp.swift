import SwiftUI
import UIKit

@main
struct BalanceCarJoystickApp: App {
    var body: some Scene {
        WindowGroup { RemoteView().preferredColorScheme(.dark) }
    }
}

private let background = Color(red: 0.043, green: 0.078, blue: 0.125)
private let panel = Color(red: 0.090, green: 0.141, blue: 0.196)
private let mint = Color(red: 0.396, green: 0.898, blue: 0.722)

private struct RemoteView: View {
    @StateObject private var remote = BluetoothRemote()
    @Environment(\.scenePhase) private var scenePhase
    @State private var choosingDevice = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("平衡车遥控").font(.largeTitle.bold()).accessibilityAddTraits(.isHeader)

            HStack(spacing: 12) {
                Circle().fill(remote.ready ? mint : Color.secondary).frame(width: 8, height: 8)
                Text(remote.status).font(.subheadline).frame(maxWidth: .infinity, alignment: .leading)
                Button(remote.hasConnection ? "断开" : "扫描 BLE") {
                    if remote.hasConnection { remote.disconnect() }
                    else {
                        remote.scan()
                        if remote.scanning { choosingDevice = true }
                    }
                }
                .font(.subheadline.bold()).buttonStyle(.borderedProminent).tint(mint).foregroundStyle(background)
            }
            .padding(12).background(panel, in: RoundedRectangle(cornerRadius: 15))

            HStack(spacing: 10) {
                stick(title: "前进 / 后退", vertical: true, position: remote.speedPosition, value: remote.speed)
                stick(title: "左转 / 右转", vertical: false, position: remote.turnPosition, value: remote.turn)
            }

            VStack(alignment: .leading, spacing: 4) {
                Text("摇杆限幅  \(Int(remote.percent))%")
                    .font(.subheadline.weight(.medium)).monospacedDigit()
                Slider(value: $remote.percent, in: 10...100, step: 1).tint(mint)
                    .accessibilityLabel("摇杆限幅")
            }
            .padding(12).background(panel, in: RoundedRectangle(cornerRadius: 15))

            Button(action: remote.neutral) {
                Text("回中").font(.headline).frame(maxWidth: .infinity).padding(.vertical, 12)
            }
            .buttonStyle(.plain).foregroundStyle(.white)
            .background(Color(red: 0.44, green: 0.23, blue: 0.23), in: RoundedRectangle(cornerRadius: 12))
            .disabled(!remote.ready)

            Text("倒车时，右杆左右对应车尾方向。松手回中，PB1 启停闭环。")
                .font(.footnote).foregroundStyle(.secondary)
            Spacer(minLength: 0)
        }
        .padding(16)
        .frame(maxWidth: 520, maxHeight: .infinity, alignment: .topLeading)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(background.ignoresSafeArea())
        .sheet(isPresented: $choosingDevice, onDismiss: remote.stopScan) {
            NavigationView {
                List {
                    if remote.scanning { ProgressView("正在扫描附近设备…") }
                    if !remote.scanning && remote.devices.isEmpty {
                        Text("请给车端 BLE 串口模块上电。")
                        Button("重新扫描", action: remote.scan)
                    }
                    ForEach(remote.devices) { device in
                        Button {
                            remote.connect(device)
                            choosingDevice = false
                        } label: {
                            VStack(alignment: .leading, spacing: 4) {
                                Text(device.name)
                                if device.advertisesUART {
                                    Text("BLE 串口服务").font(.caption).foregroundStyle(.secondary)
                                }
                            }
                        }
                    }
                }
                .navigationTitle("选择 BLE 模块")
                .navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .cancellationAction) { Button("取消") { choosingDevice = false } } }
            }
            .navigationViewStyle(.stack)
        }
        .onChange(of: scenePhase) { phase in
            if phase != .active { remote.suspend() }
        }
    }

    private func stick(title: String, vertical: Bool, position: Double, value: Int) -> some View {
        VStack(spacing: 2) {
            Text(title).font(.subheadline.weight(.medium))
            StickPad(vertical: vertical, position: position, enabled: remote.ready,
                     generation: remote.inputReset, change: remote.setPosition)
                .frame(height: 140)
            Text("\(value) / 127").font(.system(.subheadline, design: .monospaced)).foregroundStyle(mint)
        }
        .padding(.vertical, 12)
        .frame(maxWidth: .infinity)
        .background(panel, in: RoundedRectangle(cornerRadius: 15))
    }
}

private struct StickPad: UIViewRepresentable {
    let vertical: Bool
    let position: Double
    let enabled: Bool
    let generation: Int
    let change: (Double, Bool, Bool, Int) -> Void

    func makeUIView(context: Context) -> Pad {
        let view = Pad()
        view.backgroundColor = .clear
        view.isAccessibilityElement = true
        view.accessibilityLabel = vertical ? "前进后退摇杆" : "左右转向摇杆"
        return view
    }

    func updateUIView(_ view: Pad, context: Context) {
        if view.generation != generation || !enabled { view.tracked = nil }
        view.vertical = vertical
        view.position = position
        view.enabled = enabled
        view.generation = generation
        view.change = change
        view.accessibilityValue = "\(Int(position * 100))%"
        view.setNeedsDisplay()
    }

    final class Pad: UIView {
        var vertical = false
        var position = 0.0
        var enabled = false
        var generation = 0
        var change: ((Double, Bool, Bool, Int) -> Void)?
        weak var tracked: UITouch?

        private var radius: CGFloat { min(bounds.width, bounds.height) * 0.44 }
        private var midpoint: CGPoint { CGPoint(x: bounds.midX, y: bounds.midY) }

        override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
            enabled && hypot(point.x - midpoint.x, point.y - midpoint.y) <= radius
        }

        override func draw(_ rect: CGRect) {
            guard let context = UIGraphicsGetCurrentContext() else { return }
            let radius = self.radius
            let center = midpoint
            func circle(at point: CGPoint, radius: CGFloat) -> CGRect {
                CGRect(x: point.x - radius, y: point.y - radius, width: radius * 2, height: radius * 2)
            }
            context.setFillColor(UIColor(red: 0.063, green: 0.106, blue: 0.161, alpha: 1).cgColor)
            context.fillEllipse(in: circle(at: center, radius: radius))
            context.setStrokeColor(UIColor(red: 0.20, green: 0.29, blue: 0.36, alpha: 1).cgColor)
            context.setLineWidth(1.4)
            context.strokeEllipse(in: circle(at: center, radius: radius))
            context.strokeEllipse(in: circle(at: center, radius: radius * 0.52))
            let travel = CGFloat(position) * radius * 0.70
            let knob = CGPoint(x: center.x + (vertical ? 0 : travel), y: center.y - (vertical ? travel : 0))
            context.setFillColor((enabled ? UIColor(mint) : UIColor.systemGray).cgColor)
            context.fillEllipse(in: circle(at: knob, radius: radius * 0.27))
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard enabled, tracked == nil, let touch = touches.first else { return }
            tracked = touch
            publish(touch)
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            if let touch = tracked, touches.contains(touch) { publish(touch) }
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { release(touches) }
        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { release(touches) }

        private func publish(_ touch: UITouch) {
            let point = touch.location(in: self)
            let delta = vertical ? midpoint.y - point.y : point.x - midpoint.x
            change?(Double(min(1, max(-1, delta / max(1, radius * 0.73)))), vertical, false, generation)
        }

        private func release(_ touches: Set<UITouch>) {
            guard let touch = tracked, touches.contains(touch) else { return }
            tracked = nil
            change?(0, vertical, true, generation)
        }
    }
}
