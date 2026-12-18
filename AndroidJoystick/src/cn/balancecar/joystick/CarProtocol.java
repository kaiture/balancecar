package cn.balancecar.joystick;

import java.nio.charset.StandardCharsets;

final class CarProtocol {
    private CarProtocol() {}

    static int axis(float fraction, int limit) {
        float clamped = Math.max(-1f, Math.min(1f, fraction));
        if (Math.abs(clamped) <= 0.12f) return 0;
        return Math.round(Math.copySign((Math.abs(clamped) - 0.12f) / 0.88f, clamped) * limit);
    }

    static int turnAxis(float fraction, int limit, int speed) {
        int turn = axis(fraction, limit);
        return speed < 0 ? -turn : turn;
    }

    static byte[] joystick(int speed, int turn) {
        return ("[joystick,0," + speed + "," + turn + ",0]").getBytes(StandardCharsets.US_ASCII);
    }
}
