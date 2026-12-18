package cn.balancecar.joystick;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanResult;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public final class MainActivity extends Activity implements DriveLink.Listener {
    private static final int BACKGROUND = 0xff0b1420;
    private static final int PANEL = 0xff172432;
    private static final int TEXT = 0xffedf5f6;
    private static final int MUTED = 0xffa3b6c5;
    private static final int MINT = 0xff65e5b8;
    private static final int PERMISSION_REQUEST = 1;

    private final Handler ui = new Handler(Looper.getMainLooper());
    private BluetoothAdapter adapter;
    private DriveLink link;
    private BluetoothLeScanner scanner;
    private ScanCallback scan;
    private boolean pendingBle;
    private boolean ready;
    private boolean closing;
    private int limit = 51;
    private float speedPosition;
    private float turnPosition;
    private TextView status;
    private TextView speedValue;
    private TextView turnValue;
    private Button connectionButton;
    private JoystickView speedStick;
    private JoystickView turnStick;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        BluetoothManager manager = getSystemService(BluetoothManager.class);
        adapter = manager == null ? null : manager.getAdapter();
        buildScreen();
        showStatus(adapter == null ? "此设备没有蓝牙" : "未连接", false);
    }

    private void buildScreen() {
        getWindow().setStatusBarColor(BACKGROUND);
        getWindow().setNavigationBarColor(BACKGROUND);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(BACKGROUND);
        scroll.setFillViewport(true);
        LinearLayout content = column();
        scroll.addView(content);
        if (Build.VERSION.SDK_INT >= 35) {
            scroll.setOnApplyWindowInsetsListener((view, insets) -> {
                android.graphics.Insets bars = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                return insets;
            });
        }
        content.setPadding(dp(20), dp(22), dp(20), dp(22));
        setContentView(scroll);

        TextView title = label("平衡车遥控", 30, TEXT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        content.addView(title);

        LinearLayout connection = card(content, 16);
        status = label("", 16, MUTED);
        status.setAccessibilityLiveRegion(TextView.ACCESSIBILITY_LIVE_REGION_POLITE);
        connection.addView(status);
        connectionButton = button("连接蓝牙", MINT, 0xff10251e);
        addWithGap(connection, connectionButton, 9);
        connectionButton.setOnClickListener(view -> chooseConnection());

        LinearLayout row = new LinearLayout(this);
        row.setMotionEventSplittingEnabled(true);
        addWithGap(content, row, 12);
        speedStick = new JoystickView(this, true, (position, released) -> {
            speedPosition = position;
            updateAxes(released);
        });
        turnStick = new JoystickView(this, false, (position, released) -> {
            turnPosition = position;
            updateAxes(released);
        });
        speedValue = addStick(row, speedStick, "前进 / 后退", false);
        turnValue = addStick(row, turnStick, "左转 / 右转", true);

        LinearLayout settings = card(content, 12);
        TextView limitLabel = label("摇杆限幅  40%", 15, TEXT);
        settings.addView(limitLabel);
        SeekBar range = new SeekBar(this);
        range.setContentDescription("摇杆限幅");
        range.setMax(90);
        range.setProgress(30);
        range.setProgressTintList(ColorStateList.valueOf(MINT));
        range.setThumbTintList(ColorStateList.valueOf(MINT));
        settings.addView(range);
        range.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                int percent = 10 + progress;
                limit = Math.round(127 * percent / 100f);
                limitLabel.setText("摇杆限幅  " + percent + "%");
                updateAxes(false);
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) {}
        });

        Button stop = button("停车 · 摇杆回中", 0xff713b3a, 0xffffe8e4);
        addWithGap(content, stop, 12);
        stop.setOnClickListener(view -> neutral());
        TextView hint = label("倒车时，右杆左右对应车尾方向。松手回中，PB1 启停闭环。", 13, MUTED);
        addWithGap(content, hint, 9);
    }

    private TextView addStick(LinearLayout row, JoystickView stick, String title, boolean second) {
        LinearLayout panel = column();
        panel.setPadding(dp(8), dp(12), dp(8), dp(10));
        panel.setBackground(rounded(PANEL, 16));
        LinearLayout.LayoutParams width = new LinearLayout.LayoutParams(0, -2, 1);
        if (second) width.leftMargin = dp(10);
        row.addView(panel, width);
        TextView heading = label(title, 15, TEXT);
        heading.setGravity(Gravity.CENTER);
        panel.addView(heading);
        panel.addView(stick, new LinearLayout.LayoutParams(-1, dp(138)));
        TextView value = label("0 / 127", 15, MINT);
        value.setGravity(Gravity.CENTER);
        value.setTypeface(Typeface.MONOSPACE);
        panel.addView(value);
        return value;
    }

    private void chooseConnection() {
        if (link != null) {
            disconnect();
            return;
        }
        if (adapter == null) return;
        if (scan != null) {
            stopScan();
            showStatus("已取消扫描", false);
            return;
        }
        String[] modes = {"HC-05 · 经典蓝牙", "BLE 串口 · FFE0 / NUS"};
        new AlertDialog.Builder(this).setTitle("选择连接方式")
                .setItems(modes, (dialog, item) -> requestConnection(item == 1))
                .setNegativeButton("取消", null).show();
    }

    private void requestConnection(boolean ble) {
        pendingBle = ble;
        List<String> permissions = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 31) {
            requirePermission(permissions, Manifest.permission.BLUETOOTH_CONNECT);
            if (ble) requirePermission(permissions, Manifest.permission.BLUETOOTH_SCAN);
        } else if (ble) {
            requirePermission(permissions, Manifest.permission.ACCESS_FINE_LOCATION);
        }
        if (permissions.isEmpty()) openConnectionChooser();
        else requestPermissions(permissions.toArray(new String[0]), PERMISSION_REQUEST);
    }

    private void requirePermission(List<String> permissions, String permission) {
        if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) permissions.add(permission);
    }

    private void openConnectionChooser() {
        if (pendingBle) scanDevices();
        else showDevices();
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request != PERMISSION_REQUEST) return;
        for (int result : results) {
            if (result != PackageManager.PERMISSION_GRANTED) {
                showStatus("缺少蓝牙权限，旧版 Android 的 BLE 扫描还需位置权限", false);
                return;
            }
        }
        if (results.length > 0) openConnectionChooser();
    }

    private void showDevices() {
        try {
            if (!adapter.isEnabled()) {
                openPairingDialog("请开启手机蓝牙，并在系统设置中配对 HC-05。");
                return;
            }
            List<BluetoothDevice> devices = new ArrayList<>(adapter.getBondedDevices());
            Collections.sort(devices, (left, right) -> deviceName(left).compareToIgnoreCase(deviceName(right)));
            if (devices.isEmpty()) {
                openPairingDialog("请先在系统蓝牙设置中配对 HC-05。");
                return;
            }
            String[] names = new String[devices.size()];
            for (int i = 0; i < devices.size(); i++) {
                BluetoothDevice device = devices.get(i);
                names[i] = deviceName(device) + "\n" + device.getAddress();
            }
            new AlertDialog.Builder(this).setTitle("选择已配对的 HC-05")
                    .setItems(names, (dialog, item) -> connect(devices.get(item), false))
                    .setNeutralButton("蓝牙设置", (dialog, item) -> openBluetoothSettings())
                    .setNegativeButton("取消", null).show();
        } catch (SecurityException exception) {
            showStatus("无法读取已配对设备，请检查蓝牙权限", false);
        }
    }

    private void scanDevices() {
        Map<String, ScanResult> found = new LinkedHashMap<>();
        try {
            scanner = adapter.getBluetoothLeScanner();
            if (scanner == null) { openPairingDialog("请先开启手机蓝牙。"); return; }
            ScanCallback attempt = new ScanCallback() {
                @Override public void onScanResult(int type, ScanResult result) {
                    ui.post(() -> {
                        if (scan == this) found.put(result.getDevice().getAddress(), result);
                    });
                }

                @Override public void onScanFailed(int error) {
                    ui.post(() -> {
                        if (scan != this) return;
                        stopScan();
                        showStatus("BLE 扫描失败（" + error + "）", false);
                    });
                }
            };
            scan = attempt;
            scanner.startScan(attempt);
            showStatus("扫描 BLE 串口设备…", false);
            ui.postDelayed(() -> {
                if (scan != attempt) return;
                stopScan();
                showBleResults(new ArrayList<>(found.values()));
            }, 5000);
        } catch (SecurityException error) {
            stopScan();
            showStatus("缺少 BLE 扫描权限", false);
        }
    }

    private void stopScan() {
        ScanCallback oldScan = scan;
        scan = null;
        if (oldScan != null && scanner != null) {
            try { scanner.stopScan(oldScan); } catch (SecurityException ignored) { }
        }
        scanner = null;
    }

    private void showBleResults(List<ScanResult> results) {
        showStatus(results.isEmpty() ? "未发现 BLE 设备，请确认车端 BLE 模块已上电" : "选择小车的 BLE 串口模块", false);
        if (results.isEmpty()) return;
        Collections.sort(results, (left, right) -> Boolean.compare(advertisesSerial(right), advertisesSerial(left)));
        String[] names = new String[results.size()];
        for (int i = 0; i < results.size(); ++i) {
            ScanResult result = results.get(i);
            String name = result.getScanRecord() == null ? null : result.getScanRecord().getDeviceName();
            names[i] = (name == null ? "未命名设备" : name) + "\n" + result.getDevice().getAddress()
                    + (advertisesSerial(result) ? " · 串口服务" : "");
        }
        new AlertDialog.Builder(this).setTitle("选择 BLE 串口模块")
                .setItems(names, (dialog, item) -> connect(results.get(item).getDevice(), true))
                .setNegativeButton("取消", null).show();
    }

    private boolean advertisesSerial(ScanResult result) {
        if (result.getScanRecord() == null || result.getScanRecord().getServiceUuids() == null) return false;
        for (android.os.ParcelUuid id : result.getScanRecord().getServiceUuids()) {
            if (id.getUuid().equals(BleLink.NUS) || id.getUuid().equals(BleLink.HM)) return true;
        }
        return false;
    }

    private void openPairingDialog(String message) {
        new AlertDialog.Builder(this).setTitle("系统蓝牙配对").setMessage(message)
                .setPositiveButton("打开设置", (dialog, item) -> openBluetoothSettings())
                .setNegativeButton("取消", null).show();
    }

    private void openBluetoothSettings() {
        startActivity(new Intent(Settings.ACTION_BLUETOOTH_SETTINGS));
    }

    private String deviceName(BluetoothDevice device) {
        String name = device.getName();
        return name == null || name.trim().isEmpty() ? "未命名设备" : name;
    }

    private void connect(BluetoothDevice device, boolean ble) {
        try {
            String name = deviceName(device);
            DriveLink attempt = ble ? new BleLink(this, device, this) : new SerialLink(device, this);
            link = attempt;
            showStatus("正在连接 " + name + "…", false);
            attempt.start();
            ui.postDelayed(() -> {
                if (link == attempt && !ready && !closing) {
                    link = null;
                    attempt.abort();
                    showStatus("连接超时，请确认模块已开机且未被占用", false);
                }
            }, 12000);
        } catch (IOException | SecurityException exception) {
            showStatus("无法建立蓝牙串口，请检查设备和权限", false);
        }
    }

    @Override public void connected(DriveLink session) {
        ui.post(() -> {
            if (session == link && !closing) showStatus("已连接 · 蓝牙串口", true);
        });
    }

    @Override public void ended(DriveLink session, String error) {
        ui.post(() -> {
            if (session != link) return;
            link = null;
            closing = false;
            showStatus(error == null ? "未连接" : error, false);
            neutral();
        });
    }

    private void disconnect() {
        DriveLink session = link;
        if (session == null || closing) return;
        boolean wasReady = ready;
        neutral();
        closing = true;
        showStatus("正在断开…", false);
        if (wasReady) {
            session.stop();
            ui.postDelayed(() -> {
                if (link == session) session.abort();
            }, 700);
        } else {
            session.abort();
        }
    }

    private void showStatus(String message, boolean connected) {
        ready = connected;
        status.setText(message);
        status.setTextColor(ready ? MINT : MUTED);
        speedStick.setEnabled(ready);
        turnStick.setEnabled(ready);
        connectionButton.setEnabled(adapter != null && !closing);
        connectionButton.setText(closing ? "正在断开…" :
                ready ? "断开连接" : link != null ? "取消连接" : scan != null ? "取消扫描" : "连接蓝牙");
    }

    private void neutral() {
        speedPosition = 0;
        turnPosition = 0;
        speedStick.release();
        turnStick.release();
    }

    private void updateAxes(boolean immediate) {
        int speed = CarProtocol.axis(speedPosition, limit);
        int turn = CarProtocol.turnAxis(turnPosition, limit, speed);
        speedValue.setText(speed + " / 127");
        turnValue.setText(turn + " / 127");
        if (ready && link != null) link.move(speed, turn, immediate);
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (!hasFocus && speedStick != null) neutral();
    }

    @Override protected void onStop() {
        if (scan != null) {
            stopScan();
            showStatus("已停止扫描", false);
        }
        disconnect();
        super.onStop();
    }

    private LinearLayout column() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private LinearLayout card(LinearLayout parent, int gap) {
        LinearLayout layout = column();
        layout.setBackground(rounded(PANEL, 16));
        layout.setPadding(dp(14), dp(12), dp(14), dp(12));
        addWithGap(parent, layout, gap);
        return layout;
    }

    private void addWithGap(LinearLayout parent, android.view.View child, int gap) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(gap);
        parent.addView(child, params);
    }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(color);
        view.setTextSize(size);
        return view;
    }

    private Button button(String text, int color, int foreground) {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextColor(new ColorStateList(
                new int[][]{{-android.R.attr.state_enabled}, {}}, new int[]{0xffa3b6c5, foreground}));
        button.setTextSize(15);
        GradientDrawable background = rounded(color, 10);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x38ffffff), background, null));
        button.setMinHeight(dp(45));
        return button;
    }

    private GradientDrawable rounded(int color, int radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(radius));
        return shape;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
