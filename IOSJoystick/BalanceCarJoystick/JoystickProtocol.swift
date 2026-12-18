import Foundation

enum JoystickProtocol {
    static func axis(_ position: Double, limit: Int) -> Int {
        let position = min(1, max(-1, position))
        guard abs(position) > 0.12 else { return 0 }
        let value = (abs(position) - 0.12) / 0.88 * Double(limit)
        return Int(floor((position < 0 ? -value : value) + 0.5))
    }

    static func turnAxis(_ position: Double, limit: Int, speed: Int) -> Int {
        let turn = axis(position, limit: limit)
        return speed < 0 ? -turn : turn
    }

    static func frame(speed: Int, turn: Int) -> Data {
        Data("[joystick,0,\(speed),\(turn),0]".utf8)
    }
}
