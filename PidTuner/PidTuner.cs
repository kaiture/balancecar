using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace BalanceCar.Tuning
{
    internal static class Program
    {
        [STAThread]
        private static void Main()
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new TunerForm());
        }
    }

    internal sealed class TunerForm : Form, IMessageFilter
    {
        private static readonly Color Canvas = Color.FromArgb(17, 23, 29);
        internal static readonly Color PanelColor = Color.FromArgb(26, 35, 43);
        private static readonly Color Field = Color.FromArgb(34, 47, 57);
        internal static readonly Color Ink = Color.FromArgb(237, 244, 247);
        internal static readonly Color Muted = Color.FromArgb(168, 187, 197);
        private static readonly Color DisabledButton = Color.FromArgb(100, 118, 128);
        internal static readonly Color Accent = Color.FromArgb(130, 231, 193);
        internal static readonly Color Warning = Color.FromArgb(255, 185, 130);
        private static readonly string[] ParameterLabels = {
            "直立环 Kp", "直立环 Ki", "直立环 Kd",
            "速度环 Kp", "速度环 Ki", "速度环 Kd",
            "转向环 Kp", "转向环 Ki", "转向环 Kd", "死区补偿", "平衡位置"
        };

        private readonly ComboBox connectionMode = new ComboBox();
        private readonly ComboBox destinations = new ComboBox();
        private readonly Label destinationLabel = Caption("设备", Muted);
        private readonly Label pinLabel = Caption("配对 PIN", Muted);
        private readonly TextBox pinField = new TextBox { Text = "1234", MaxLength = 16, Width = 96 };
        private readonly TextBox[] parameters = new TextBox[PidProtocol.ValueCount];
        private readonly Button refreshButton = ActionButton("刷新", false);
        private readonly Button connectButton = ActionButton("连接", true);
        private readonly Button readButton = ActionButton("读取板端", false);
        private readonly Button writeButton = ActionButton("写入并回读", true);
        private readonly Button tuningPage = ActionButton("PID 调参", true);
        private readonly Button remotePage = ActionButton("遥控", false);
        private readonly RemoteControl remoteControl = new RemoteControl();
        private readonly TableLayoutPanel tuningPanel = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 2 };
        private readonly Label status = Caption("", Muted);
        private readonly Timer timer = new Timer { Interval = 50 };
        private readonly Stopwatch responseClock = new Stopwatch();
        private readonly PidProtocol decoder = new PidProtocol();
        private IPidConnection connection;
        private bool scanning;
        private bool connecting;
        private bool valuesKnown;
        private bool awaitingReply;
        private bool writing;
        private bool includeAngleTrim = true;
        private bool remoteVisible;
        private bool remoteCommandActive;
        private int requestId;

        internal TunerForm()
        {
            Text = "平衡车调参与遥控";
            Font = new Font("Microsoft YaHei UI", 10);
            AutoScaleMode = AutoScaleMode.Dpi;
            BackColor = Canvas;
            ForeColor = Ink;
            ClientSize = new Size(700, 566);
            MinimumSize = SizeFromClientSize(ClientSize);
            StartPosition = FormStartPosition.CenterScreen;

            var root = new TableLayoutPanel {
                Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 5,
                Padding = new Padding(22, 16, 22, 16)
            };
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 55));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 100));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 43));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, 49));
            Controls.Add(root);

            Label title = Caption("平衡车调参与遥控", Ink);
            title.Font = new Font(Font.FontFamily, 22, FontStyle.Bold);
            root.Controls.Add(title, 0, 0);

            var connectionPanel = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 2 };
            connectionPanel.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
            connectionPanel.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
            var modeRow = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false, Margin = new Padding(0) };
            Label modeLabel = Caption("连接方式", Muted);
            modeLabel.Margin = new Padding(0, 11, 8, 0);
            modeRow.Controls.Add(modeLabel);
            StylePicker(connectionMode, 138, "连接方式");
            connectionMode.Items.AddRange(new object[] { "蓝牙直连", "COM 串口" });
            connectionMode.SelectedIndex = 0;
            modeRow.Controls.Add(connectionMode);
            pinLabel.Margin = new Padding(12, 11, 8, 0);
            modeRow.Controls.Add(pinLabel);
            pinField.AccessibleName = "蓝牙配对 PIN";
            pinField.BackColor = Field;
            pinField.ForeColor = Ink;
            pinField.BorderStyle = BorderStyle.FixedSingle;
            pinField.Margin = new Padding(0, 9, 0, 0);
            modeRow.Controls.Add(pinField);
            connectionPanel.Controls.Add(modeRow, 0, 0);

            var deviceRow = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false, Margin = new Padding(0) };
            destinationLabel.Margin = new Padding(0, 11, 8, 0);
            destinationLabel.AutoSize = false;
            destinationLabel.Size = new Size(60, 22);
            deviceRow.Controls.Add(destinationLabel);
            StylePicker(destinations, 325, "蓝牙设备或 COM 口");
            destinations.DropDownWidth = 455;
            deviceRow.Controls.Add(destinations);
            deviceRow.Controls.Add(refreshButton);
            deviceRow.Controls.Add(connectButton);
            connectionPanel.Controls.Add(deviceRow, 0, 1);
            root.Controls.Add(connectionPanel, 0, 1);

            var pages = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false, Margin = new Padding(0) };
            pages.Controls.Add(tuningPage);
            pages.Controls.Add(remotePage);
            root.Controls.Add(pages, 0, 2);

            var content = new Panel { Dock = DockStyle.Fill, Margin = new Padding(0) };
            tuningPanel.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            tuningPanel.RowStyles.Add(new RowStyle(SizeType.Absolute, 58));
            content.Controls.Add(tuningPanel);
            content.Controls.Add(remoteControl);
            root.Controls.Add(content, 0, 3);

            var table = new TableLayoutPanel {
                Dock = DockStyle.Fill, BackColor = PanelColor, ColumnCount = 4, RowCount = 6,
                Padding = new Padding(15, 7, 15, 6), Margin = new Padding(0)
            };
            table.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 96));
            for (int i = 0; i < 3; ++i)
                table.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f / 3f));
            for (int i = 0; i < table.RowCount; ++i)
                table.RowStyles.Add(new RowStyle(SizeType.Percent, 100f / table.RowCount));

            string[] gains = { "Kp", "Ki", "Kd" };
            string[] loops = { "直立环", "速度环", "转向环" };
            for (int i = 0; i < gains.Length; ++i)
                AddTableLabel(table, gains[i], i + 1, 0, Accent);
            for (int row = 0; row < loops.Length; ++row)
            {
                AddTableLabel(table, loops[row], 0, row + 1, Ink);
                for (int column = 0; column < gains.Length; ++column)
                    AddParameter(table, 3 * row + column, column + 1, row + 1);
            }
            AddTableLabel(table, "死区补偿", 0, 4, Ink);
            AddParameter(table, 9, 1, 4);
            AddTableLabel(table, "OutOffset（PWM）", 2, 4, Muted, 2);
            AddTableLabel(table, "平衡位置", 0, 5, Ink);
            AddParameter(table, PidProtocol.AngleTrimIndex, 1, 5);
            AddTableLabel(table, "角度零点偏移（°）", 2, 5, Muted, 2);
            tuningPanel.Controls.Add(table, 0, 0);

            var actions = new FlowLayoutPanel {
                Dock = DockStyle.Fill, WrapContents = false, Padding = new Padding(0, 10, 0, 0)
            };
            actions.Controls.Add(readButton);
            actions.Controls.Add(writeButton);
            Label note = Caption("参数即时生效，重启后恢复固件默认值", Muted);
            note.Margin = new Padding(10, 11, 0, 0);
            actions.Controls.Add(note);
            tuningPanel.Controls.Add(actions, 0, 1);

            status.AutoSize = false;
            status.Dock = DockStyle.Fill;
            status.Padding = new Padding(10, 3, 10, 3);
            status.BackColor = PanelColor;
            root.Controls.Add(status, 0, 4);

            connectionMode.SelectedIndexChanged += delegate { ChangeConnectionMode(); };
            destinations.SelectedIndexChanged += delegate { UpdateControls(); };
            refreshButton.Click += async delegate { await RefreshDestinations(); };
            connectButton.Click += async delegate { await ToggleConnection(); };
            readButton.Click += delegate { SendRequest(null); };
            writeButton.Click += delegate { WriteParameters(); };
            tuningPage.Click += delegate { ShowRemotePage(false); };
            remotePage.Click += delegate { ShowRemotePage(true); };
            remoteControl.DemandChanged += delegate {
                if (remoteCommandActive && remoteControl.Speed == 0 && remoteControl.Turn == 0)
                    SendRemote(0, 0);
            };
            remoteControl.StopRequested += delegate { StopRemote(true); };
            timer.Tick += delegate { PollConnection(); };
            Deactivate += delegate { StopRemote(); };
            FormClosed += delegate {
                Application.RemoveMessageFilter(this);
                timer.Dispose();
                StopRemote();
                CloseConnection();
            };
            Application.AddMessageFilter(this);
            ShowRemotePage(false);
            ChangeConnectionMode();
            timer.Start();
        }

        internal static Label Caption(string text, Color color)
        {
            return new Label { Text = text, AutoSize = true, ForeColor = color, TextAlign = ContentAlignment.MiddleLeft };
        }

        private static void StylePicker(ComboBox picker, int width, string accessibleName)
        {
            picker.AccessibleName = accessibleName;
            picker.DropDownStyle = ComboBoxStyle.DropDownList;
            picker.FlatStyle = FlatStyle.Flat;
            picker.BackColor = Field;
            picker.ForeColor = Ink;
            picker.Margin = new Padding(0, 9, 8, 0);
            picker.Width = width;
        }

        internal static Button ActionButton(string text, bool primary)
        {
            var button = new Button {
                Text = text, AutoSize = true, MinimumSize = new Size(67, 34),
                Padding = new Padding(6, 0, 6, 0), Margin = new Padding(0, 4, 8, 4),
                FlatStyle = FlatStyle.Flat, BackColor = primary ? Accent : Field,
                ForeColor = primary ? Canvas : Ink, UseVisualStyleBackColor = false
            };
            button.FlatAppearance.BorderSize = 0;
            return button;
        }

        private static void AddTableLabel(TableLayoutPanel table, string text, int column, int row, Color color,
            int columnSpan = 1)
        {
            Label label = Caption(text, color);
            label.Anchor = AnchorStyles.Left;
            table.Controls.Add(label, column, row);
            table.SetColumnSpan(label, columnSpan);
        }

        private void AddParameter(TableLayoutPanel table, int index, int column, int row)
        {
            parameters[index] = new TextBox {
                AccessibleName = ParameterLabels[index], Anchor = AnchorStyles.Left | AnchorStyles.Right,
                BorderStyle = BorderStyle.FixedSingle, BackColor = Field, ForeColor = Ink,
                TextAlign = HorizontalAlignment.Right, Margin = new Padding(3, 0, 10, 0)
            };
            table.Controls.Add(parameters[index], column, row);
        }

        private void SetStatus(string message, Color color)
        {
            status.Text = message;
            status.ForeColor = color;
        }

        private void UpdateControls()
        {
            bool connected = connection != null;
            bool canChoose = !connected && !connecting && !scanning;
            connectionMode.Enabled = canChoose;
            destinations.Enabled = canChoose;
            pinField.Enabled = canChoose;
            SetButtonState(refreshButton, canChoose, Field);
            SetButtonState(connectButton, connected || (canChoose && destinations.SelectedIndex >= 0), Accent);
            connectButton.Text = connected ? "断开" : connecting ? "连接中…" : "连接";
            SetButtonState(readButton, connected && !awaitingReply, Field);
            SetButtonState(writeButton, readButton.Enabled && valuesKnown, Accent);
            remoteControl.Enabled = connected && !awaitingReply;
            foreach (TextBox parameter in parameters)
                parameter.ReadOnly = !writeButton.Enabled;
            parameters[PidProtocol.AngleTrimIndex].ReadOnly |= !includeAngleTrim;
        }

        private bool UseBluetooth { get { return connectionMode.SelectedIndex == 0; } }

        private void ShowRemotePage(bool showRemote)
        {
            if (!showRemote)
                StopRemote();
            remoteVisible = showRemote;
            tuningPanel.Visible = !showRemote;
            remoteControl.Visible = showRemote;
            tuningPage.BackColor = showRemote ? Field : Accent;
            tuningPage.ForeColor = showRemote ? Ink : Canvas;
            remotePage.BackColor = showRemote ? Accent : Field;
            remotePage.ForeColor = showRemote ? Canvas : Ink;
        }

        bool IMessageFilter.PreFilterMessage(ref Message message)
        {
            const int KeyDown = 0x0100;
            const int KeyUp = 0x0101;
            if (!remoteVisible || !remoteControl.Enabled || ActiveForm != this
                || (message.Msg != KeyDown && message.Msg != KeyUp))
                return false;
            bool down = message.Msg == KeyDown;
            if (down && (ModifierKeys & (Keys.Control | Keys.Alt)) != 0)
                return false;
            bool repeat = (message.LParam.ToInt64() & (1L << 30)) != 0;
            return remoteControl.HandleKey((Keys)message.WParam.ToInt32(), down, repeat);
        }

        private void PollConnection()
        {
            PollReply();
            if (!remoteVisible || !remoteControl.Enabled)
                return;
            if (ActiveForm != this)
            {
                StopRemote();
                return;
            }
            if (remoteControl.Speed != 0 || remoteControl.Turn != 0)
                SendRemote(remoteControl.Speed, remoteControl.Turn);
        }

        private void StopRemote(bool force = false)
        {
            bool sendNeutral = force || remoteCommandActive;
            remoteCommandActive = false;
            remoteControl.ClearInput();
            if (sendNeutral && connection != null)
                SendRemote(0, 0);
        }

        private void SendRemote(int speed, int turn)
        {
            try
            {
                connection.Write(RemoteControl.Frame(speed, turn));
                remoteCommandActive = speed != 0 || turn != 0;
            }
            catch (Exception error)
            {
                if (!IsConnectionError(error))
                    throw;
                CloseConnection();
                SetStatus("遥控连接已中断。" + error.Message, Warning);
            }
        }

        private static void SetButtonState(Button button, bool enabled, Color activeColor)
        {
            button.Enabled = enabled;
            button.BackColor = enabled ? activeColor : DisabledButton;
        }

        private void ChangeConnectionMode()
        {
            destinations.Items.Clear();
            destinationLabel.Text = UseBluetooth ? "设备" : "串口";
            pinField.Visible = UseBluetooth;
            pinLabel.Visible = UseBluetooth;
            refreshButton.Text = UseBluetooth ? "扫描" : "刷新";
            if (UseBluetooth)
                SetStatus("给 HC-05 上电并断开手机遥控，然后点击「扫描」。", Muted);
            else
                RefreshPorts();
            UpdateControls();
        }

        private void RefreshPorts()
        {
            string selected = destinations.SelectedItem as string;
            string[] names = SerialPort.GetPortNames().OrderBy(name => name).ToArray();
            destinations.Items.Clear();
            destinations.Items.AddRange(names);
            destinations.SelectedIndex = Array.IndexOf(names, selected);
            if (destinations.SelectedIndex < 0 && names.Length == 1)
                destinations.SelectedIndex = 0;
            SetStatus(names.Length == 0 ? "未发现串口。请先在 Windows 中配对 HC-05，再刷新。"
                : "请选择 HC-05 的传出 COM 口，然后连接。", Muted);
            UpdateControls();
        }

        private async Task RefreshDestinations()
        {
            if (!UseBluetooth)
            {
                RefreshPorts();
                return;
            }

            var previouslySelected = destinations.SelectedItem as ClassicBluetoothDevice;
            scanning = true;
            SetStatus("正在扫描经典蓝牙设备，约需 8 秒…", Muted);
            UpdateControls();
            try
            {
                ClassicBluetoothDevice[] devices = await Task.Run(() => ClassicBluetoothDevice.Scan());
                if (IsDisposed || Disposing)
                    return;

                destinations.Items.Clear();
                destinations.Items.AddRange(devices);
                ClassicBluetoothDevice[] matches = devices.Where(device => device.IsHc05).ToArray();
                ClassicBluetoothDevice selected = previouslySelected == null ? null
                    : devices.FirstOrDefault(device => device.Address == previouslySelected.Address);
                destinations.SelectedItem = selected ?? (matches.Length == 1 ? matches[0] : null);

                if (matches.Length > 0)
                    SetStatus("找到 HC-05。选中小车的设备后点击「连接」。", Accent);
                else if (devices.Length == 0)
                    SetStatus("未发现经典蓝牙设备。确认电脑蓝牙已开启、HC-05 已上电。", Warning);
                else
                    SetStatus("未发现名称为 HC-05 的设备。可给小车断电再上电，用列表和地址对比。", Warning);
            }
            catch (Win32Exception error)
            {
                if (!IsDisposed && !Disposing)
                    SetStatus("蓝牙扫描失败。" + error.Message, Warning);
            }
            finally
            {
                scanning = false;
                if (!IsDisposed && !Disposing)
                    UpdateControls();
            }
        }

        private async Task ToggleConnection()
        {
            if (connection != null)
            {
                StopRemote();
                CloseConnection();
                SetStatus("已断开。", Muted);
                return;
            }

            object selected = destinations.SelectedItem;
            if (selected == null)
                return;
            var device = selected as ClassicBluetoothDevice;
            string pin = pinField.Text;
            if (device != null && (pin.Length == 0 || pin.Any(character => character < 32 || character > 126)))
            {
                SetStatus("请输入配对 PIN，例如 1234 或 0000。", Warning);
                pinField.Focus();
                return;
            }

            connecting = true;
            SetStatus(device != null ? "正在配对并打开 " + device.Name + " 的蓝牙串口…"
                : "正在打开 " + selected + "…", Muted);
            UpdateControls();
            IPidConnection candidate;
            try
            {
                candidate = await Task.Run(() => device != null ? device.Connect(pin)
                    : new SerialPidConnection((string)selected));
            }
            catch (Exception error)
            {
                if (!IsConnectionError(error))
                    throw;
                connecting = false;
                if (!IsDisposed && !Disposing)
                {
                    SetStatus("连接失败。" + error.Message, Warning);
                    UpdateControls();
                }
                return;
            }

            connecting = false;
            if (IsDisposed || Disposing)
            {
                candidate.Dispose();
                return;
            }
            connection = candidate;
            includeAngleTrim = true;
            decoder.Reset();
            SendRequest(null);
        }

        private static bool IsConnectionError(Exception error)
        {
            return error is IOException || error is UnauthorizedAccessException || error is InvalidOperationException
                || error is TimeoutException || error is ArgumentException || error is Win32Exception;
        }

        private void CloseConnection()
        {
            IPidConnection connected = connection;
            connection = null;
            remoteCommandActive = false;
            remoteControl.ClearInput();
            remoteControl.SetBoardGains(null);
            if (connected != null)
            {
                try { connected.Dispose(); }
                catch (Exception error)
                {
                    if (!IsConnectionError(error))
                        throw;
                }
            }
            awaitingReply = false;
            valuesKnown = false;
            responseClock.Reset();
            decoder.Reset();
            foreach (TextBox parameter in parameters)
                parameter.Clear();
            UpdateControls();
        }

        private void WriteParameters()
        {
            var values = new float[includeAngleTrim ? PidProtocol.ValueCount : PidProtocol.LegacyValueCount];
            for (int i = 0; i < values.Length; ++i)
            {
                bool isTrim = i == PidProtocol.AngleTrimIndex;
                if (!PidProtocol.TryParseValue(parameters[i].Text, out values[i], isTrim ? PidProtocol.AngleTrimLimit : 1000000))
                {
                    SetStatus(isTrim ? "平衡位置请输入 −20 到 +20 度，小数请使用点号。"
                        : ParameterLabels[i] + " 的数值无效。小数请使用点号。", Warning);
                    parameters[i].Focus();
                    return;
                }
            }
            SendRequest(values);
        }

        private void SendRequest(float[] values)
        {
            requestId = requestId % 65535 + 1;
            writing = values != null;
            try
            {
                connection.Write(PidProtocol.Request(requestId, values, includeAngleTrim));
                awaitingReply = true;
                responseClock.Restart();
                SetStatus(connection.Name + (writing ? "  等待板端确认写入…" : "  正在读取参数…"), Muted);
                UpdateControls();
            }
            catch (Exception error)
            {
                if (!IsConnectionError(error))
                    throw;
                string message = writing ? "发送中断。重新连接并读取板端参数。" : "发送失败。";
                CloseConnection();
                SetStatus(message + error.Message, Warning);
            }
        }

        private void PollReply()
        {
            if (connection == null)
                return;

            string data;
            try { data = connection.ReadAvailable(); }
            catch (Exception error)
            {
                if (!IsConnectionError(error))
                    throw;
                CloseConnection();
                SetStatus("连接已中断。" + error.Message, Warning);
                return;
            }

            foreach (char character in data)
            {
                string[] frame = decoder.Push(character);
                float[] values;
                string error;
                if (!awaitingReply || !PidProtocol.TryReadReply(frame, requestId, out values, out error, includeAngleTrim))
                    continue;

                awaitingReply = false;
                responseClock.Reset();
                if (values == null)
                {
                    if (includeAngleTrim && !writing && error == "command")
                    {
                        includeAngleTrim = false;
                        parameters[PidProtocol.AngleTrimIndex].Clear();
                        SendRequest(null);
                        continue;
                    }
                    SetStatus("板端拒绝请求。返回 " + error + "。", Warning);
                }
                else
                {
                    for (int i = 0; i < values.Length; ++i)
                        parameters[i].Text = values[i].ToString("R", CultureInfo.InvariantCulture);
                    remoteControl.SetBoardGains(values);
                    valuesKnown = true;
                    string message = writing ? "  写入成功，已回读板端数值。" : "  已读取板端参数。";
                    if (!includeAngleTrim)
                        message += " 平衡位置需更新固件。";
                    SetStatus(connection.Name + message, Accent);
                }
                UpdateControls();
            }

            if (awaitingReply && responseClock.ElapsedMilliseconds >= 2500)
            {
                awaitingReply = false;
                valuesKnown = false;
                remoteControl.SetBoardGains(null);
                responseClock.Reset();
                decoder.Reset();
                SetStatus(writing ? "写入结果未确认，请先重新读取板端参数。"
                    : UseBluetooth ? "蓝牙已连接，板端未回复。请检查调参版固件和 HC-05 串口接线。"
                    : "板端未回复。请检查小车电源、传出 COM 口和调参版固件。", Warning);
                UpdateControls();
            }
        }
    }
}
