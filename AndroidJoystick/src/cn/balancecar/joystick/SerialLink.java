package cn.balancecar.joystick;

import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothSocket;
import android.os.SystemClock;
import java.io.IOException;
import java.io.OutputStream;
import java.util.UUID;

final class SerialLink implements DriveLink {
    private static final UUID SPP = UUID.fromString("00001101-0000-1000-8000-00805f9b34fb");
    private static final int FRAME_PERIOD_MS = 60;
    private static final byte[] NEUTRAL = CarProtocol.joystick(0, 0);

    private final BluetoothSocket socket;
    private final Listener listener;
    private int speed;
    private int turn;
    private boolean urgent;
    private boolean stopping;

    SerialLink(BluetoothDevice device, Listener listener) throws IOException {
        this.socket = device.createRfcommSocketToServiceRecord(SPP);
        this.listener = listener;
    }

    @Override public void start() {
        new Thread(this::run, "HC-05 SPP").start();
    }

    @Override public synchronized void move(int speed, int turn, boolean sendNow) {
        this.speed = speed;
        this.turn = turn;
        urgent |= sendNow;
        notifyAll();
    }

    @Override public synchronized void stop() {
        stopping = true;
        notifyAll();
    }

    @Override public void abort() {
        stop();
        new Thread(this::closeSocket, "HC-05 close").start();
    }

    private void run() {
        boolean connected = false;
        String error = null;
        try {
            socket.connect();
            connected = true;
            OutputStream output = socket.getOutputStream();
            output.write(NEUTRAL);
            listener.connected(this);
            sendFrames(output);
        } catch (IOException | SecurityException exception) {
            synchronized (this) {
                if (!stopping) error = connected ? "蓝牙连接已断开" : "连接失败，请确认 HC-05 已配对并开启 SPP";
            }
        } catch (InterruptedException exception) {
            Thread.currentThread().interrupt();
        } finally {
            closeSocket();
            listener.ended(this, error);
        }
    }

    private void sendFrames(OutputStream output) throws IOException, InterruptedException {
        long nextFrame = SystemClock.elapsedRealtime() + FRAME_PERIOD_MS;
        while (true) {
            byte[] frame;
            boolean finalFrame;
            synchronized (this) {
                long delay = nextFrame - SystemClock.elapsedRealtime();
                if (!stopping && !urgent && delay > 0) {
                    wait(delay);
                    continue;
                }
                finalFrame = stopping;
                if (finalFrame) {
                    frame = NEUTRAL;
                } else {
                    frame = CarProtocol.joystick(speed, turn);
                    urgent = false;
                    nextFrame = SystemClock.elapsedRealtime() + FRAME_PERIOD_MS;
                }
            }
            output.write(frame);
            if (finalFrame) return;
        }
    }

    private void closeSocket() {
        try {
            socket.close();
        } catch (IOException ignored) {
            // The socket may already have disconnected.
        }
    }
}
