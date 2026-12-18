package cn.balancecar.joystick;

import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.BluetoothStatusCodes;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import java.util.Arrays;
import java.util.UUID;

final class BleLink extends BluetoothGattCallback implements DriveLink {
    static final UUID NUS = UUID.fromString("6e400001-b5a3-f393-e0a9-e50e24dcca9e");
    static final UUID HM = UUID.fromString("0000ffe0-0000-1000-8000-00805f9b34fb");
    private static final UUID NUS_RX = UUID.fromString("6e400002-b5a3-f393-e0a9-e50e24dcca9e");
    private static final UUID HM_RX = UUID.fromString("0000ffe1-0000-1000-8000-00805f9b34fb");
    private static final int ATT_PAYLOAD = 20;

    // Transport state and callbacks run on the main thread. Keep at most one frame in flight.
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Context context;
    private final BluetoothDevice device;
    private final Listener listener;
    private final Runnable heartbeat = this::heartbeat;
    private final Runnable writeTimeout = () -> finish("BLE 串口写入超时");
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic writable;
    private int writeType;
    private byte[] pending;
    private int offset;
    private int speed;
    private int turn;
    private boolean writing;
    private boolean stopping;
    private boolean ended;

    BleLink(Context context, BluetoothDevice device, Listener listener) {
        this.context = context.getApplicationContext();
        this.device = device;
        this.listener = listener;
    }

    @Override public void start() {
        try {
            gatt = device.connectGatt(context, false, this, BluetoothDevice.TRANSPORT_LE);
            if (gatt == null) finish("无法打开 BLE 连接");
        } catch (SecurityException error) {
            finish("缺少蓝牙连接权限");
        }
    }

    @Override public void move(int speed, int turn, boolean sendNow) {
        if (writable == null || stopping) return;
        this.speed = speed;
        this.turn = turn;
        if (sendNow) queueFrame();
    }

    @Override public void stop() {
        if (ended || stopping) return;
        if (writable == null) { abort(); return; }
        stopping = true;
        speed = turn = 0;
        ui.removeCallbacks(heartbeat);
        queueFrame();
    }

    @Override public void abort() { finish(null); }

    @Override public void onConnectionStateChange(BluetoothGatt session, int status, int state) {
        ui.post(() -> {
            if (gatt != session || ended) return;
            if (status != BluetoothGatt.GATT_SUCCESS || state == BluetoothProfile.STATE_DISCONNECTED) {
                finish(stopping ? null : "BLE 连接已断开");
            } else if (state == BluetoothProfile.STATE_CONNECTED) {
                try {
                    if (!session.discoverServices()) finish("无法读取 BLE 串口服务");
                } catch (SecurityException error) {
                    finish("缺少蓝牙连接权限");
                }
            }
        });
    }

    @Override public void onServicesDiscovered(BluetoothGatt session, int status) {
        ui.post(() -> {
            if (gatt != session || ended) return;
            if (status != BluetoothGatt.GATT_SUCCESS) { finish("无法读取 BLE 串口服务"); return; }
            writable = findWritable(session, NUS, NUS_RX);
            if (writable == null) writable = findWritable(session, HM, HM_RX);
            if (writable == null) { finish("设备没有可写的 NUS 或 FFE0/FFE1 串口服务"); return; }
            writeType = (writable.getProperties() & BluetoothGattCharacteristic.PROPERTY_WRITE) != 0
                    ? BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT : BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE;
            queueFrame();
            if (!ended) {
                listener.connected(this);
                ui.postDelayed(heartbeat, 60);
            }
        });
    }

    @Override public void onCharacteristicWrite(BluetoothGatt session, BluetoothGattCharacteristic characteristic, int status) {
        ui.post(() -> {
            if (gatt != session || writable == null || !writable.getUuid().equals(characteristic.getUuid())
                    || !writing || ended) return;
            ui.removeCallbacks(writeTimeout);
            writing = false;
            if (status != BluetoothGatt.GATT_SUCCESS) { finish("BLE 串口写入失败"); return; }
            flush();
        });
    }

    private static BluetoothGattCharacteristic findWritable(BluetoothGatt session, UUID serviceId, UUID receiveId) {
        BluetoothGattService service = session.getService(serviceId);
        BluetoothGattCharacteristic target = service == null ? null : service.getCharacteristic(receiveId);
        int allowed = BluetoothGattCharacteristic.PROPERTY_WRITE | BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE;
        return target != null && (target.getProperties() & allowed) != 0 ? target : null;
    }

    private void heartbeat() {
        if (ended || stopping || writable == null) return;
        if (!writing && pending == null) queueFrame();
        if (!ended) ui.postDelayed(heartbeat, 60);
    }

    private void queueFrame() {
        // A new '[' lets the STM32 discard a partial command if the operator released a stick.
        pending = CarProtocol.joystick(speed, turn);
        offset = 0;
        flush();
    }

    @SuppressWarnings("deprecation")
    private void flush() {
        if (ended || writing) return;
        if (pending == null) {
            if (stopping) finish(null);
            return;
        }
        int end = Math.min(offset + ATT_PAYLOAD, pending.length);
        byte[] part = Arrays.copyOfRange(pending, offset, end);
        try {
            boolean accepted;
            if (Build.VERSION.SDK_INT >= 33) {
                accepted = gatt.writeCharacteristic(writable, part, writeType) == BluetoothStatusCodes.SUCCESS;
            } else {
                writable.setWriteType(writeType);
                writable.setValue(part);
                accepted = gatt.writeCharacteristic(writable);
            }
            if (!accepted) { finish("BLE 串口拒绝写入"); return; }
            writing = true;
            offset = end;
            if (end == pending.length) pending = null;
            ui.postDelayed(writeTimeout, 350);
        } catch (SecurityException error) {
            finish("缺少蓝牙连接权限");
        }
    }

    private void finish(String error) {
        if (ended) return;
        ended = true;
        ui.removeCallbacks(heartbeat);
        ui.removeCallbacks(writeTimeout);
        BluetoothGatt session = gatt;
        gatt = null;
        writable = null;
        pending = null;
        if (session != null) {
            try { session.disconnect(); } catch (SecurityException ignored) { }
            try { session.close(); } catch (SecurityException ignored) { }
        }
        listener.ended(this, error);
    }
}
