using System;
using System.Drawing;
using System.Globalization;
using System.Windows.Forms;

namespace BalanceCar.Tuning
{
    internal sealed class RemoteControl : UserControl
    {
        [Flags]
        private enum Direction { None = 0, Forward = 1, Reverse = 2, Left = 4, Right = 8 }

        private readonly TrackBar strength = new TrackBar {
            Minimum = 5, Maximum = 100, Value = 20, TickFrequency = 10,
            SmallChange = 5, LargeChange = 10, Dock = DockStyle.Top, AccessibleName = "遥控限幅"
        };
        private readonly Label strengthLabel = TunerForm.Caption("", TunerForm.Ink);
        private readonly Label demandLabel = TunerForm.Caption("", TunerForm.Muted);
        private readonly Label gainNote = TunerForm.Caption("", TunerForm.Warning);
        private Direction keys;
        private Direction mouse;

        internal event EventHandler DemandChanged;
        internal event EventHandler StopRequested;

        internal RemoteControl()
        {
            Dock = DockStyle.Fill;
            BackColor = TunerForm.PanelColor;

            var layout = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 1, Padding = new Padding(16) };
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 54));
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 46));
            Controls.Add(layout);

            var pad = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 3, RowCount = 3, Margin = new Padding(0, 12, 12, 12) };
            for (int i = 0; i < 3; ++i)
            {
                pad.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f / 3));
                pad.RowStyles.Add(new RowStyle(SizeType.Percent, 100f / 3));
            }
            AddDirection(pad, "W  前进", Direction.Forward, 1, 0);
            AddDirection(pad, "A  左转", Direction.Left, 0, 1);
            AddDirection(pad, "D  右转", Direction.Right, 2, 1);
            AddDirection(pad, "S  后退", Direction.Reverse, 1, 2);
            Button stop = TunerForm.ActionButton("回中", false);
            stop.AccessibleName = "回中（空格）";
            stop.Dock = DockStyle.Fill;
            stop.Margin = new Padding(3);
            stop.ForeColor = TunerForm.Warning;
            stop.Click += delegate { RequestStop(); };
            pad.Controls.Add(stop, 1, 1);
            layout.Controls.Add(pad, 0, 0);

            var settings = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 6, Padding = new Padding(8, 18, 0, 0) };
            foreach (int height in new[] { 25, 43, 31, 29, 31 })
                settings.RowStyles.Add(new RowStyle(SizeType.Absolute, height));
            settings.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            settings.Controls.Add(strengthLabel, 0, 0);
            settings.Controls.Add(strength, 0, 1);
            settings.Controls.Add(demandLabel, 0, 2);
            settings.Controls.Add(TunerForm.Caption("按住 WASD 或按钮行驶，松手回中。", TunerForm.Muted), 0, 3);
            settings.Controls.Add(TunerForm.Caption("空格回中。小车闭环由 PB1 启停。", TunerForm.Muted), 0, 4);
            settings.Controls.Add(gainNote, 0, 5);
            layout.Controls.Add(settings, 1, 0);

            strength.ValueChanged += delegate { RefreshDemand(); };
            RefreshDemand();
        }

        internal int Speed { get { return Axis(Direction.Forward, Direction.Reverse); } }
        internal int Turn
        {
            get
            {
                int turn = Axis(Direction.Right, Direction.Left);
                // 倒车时，左右表示车尾驶向哪一侧。
                return Speed < 0 ? -turn : turn;
            }
        }

        internal static string Frame(int speed, int turn)
        {
            return String.Format(CultureInfo.InvariantCulture, "[joystick,0,{0},{1},0]", speed, turn);
        }

        internal void SetBoardGains(float[] values)
        {
            bool speedOff = values != null && values[3] == 0 && values[4] == 0 && values[5] == 0;
            bool turnOff = values != null && values[6] == 0 && values[7] == 0 && values[8] == 0;
            gainNote.Text = speedOff && turnOff ? "板端速度环和转向环增益均为 0。"
                : speedOff ? "板端速度环增益全为 0，前后控制无效。"
                : turnOff ? "板端转向环增益全为 0，左右控制无效。" : "";
        }

        internal bool HandleKey(Keys key, bool down, bool repeat)
        {
            if (key == Keys.Space)
            {
                if (down && !repeat)
                    RequestStop();
                return true;
            }

            Direction direction;
            switch (key)
            {
                case Keys.W: direction = Direction.Forward; break;
                case Keys.S: direction = Direction.Reverse; break;
                case Keys.A: direction = Direction.Left; break;
                case Keys.D: direction = Direction.Right; break;
                default: return false;
            }
            if (!down || !repeat)
            {
                Direction next = down ? keys | direction : keys & ~direction;
                if (next != keys)
                {
                    keys = next;
                    RefreshDemand();
                }
            }
            return true;
        }

        internal void ClearInput()
        {
            if (keys == Direction.None && mouse == Direction.None)
                return;
            keys = Direction.None;
            mouse = Direction.None;
            RefreshDemand();
        }

        private int Axis(Direction positive, Direction negative)
        {
            Direction held = keys | mouse;
            int limit = (127 * strength.Value + 50) / 100;
            int sign = ((held & positive) != 0 ? 1 : 0) - ((held & negative) != 0 ? 1 : 0);
            return sign * limit;
        }

        private void AddDirection(TableLayoutPanel pad, string caption, Direction direction, int column, int row)
        {
            Button button = TunerForm.ActionButton(caption, false);
            button.Dock = DockStyle.Fill;
            button.Margin = new Padding(3);
            button.MouseDown += delegate(object sender, MouseEventArgs mouseEvent) {
                if (mouseEvent.Button == MouseButtons.Left)
                {
                    mouse = direction;
                    RefreshDemand();
                }
            };
            button.MouseUp += delegate { ReleaseMouse(direction); };
            button.MouseLeave += delegate { ReleaseMouse(direction); };
            button.MouseCaptureChanged += delegate { if (!button.Capture) ReleaseMouse(direction); };
            pad.Controls.Add(button, column, row);
        }

        private void ReleaseMouse(Direction direction)
        {
            if (mouse != direction)
                return;
            mouse = Direction.None;
            RefreshDemand();
        }

        private void RequestStop()
        {
            if (StopRequested != null)
                StopRequested(this, EventArgs.Empty);
        }

        private void RefreshDemand()
        {
            strengthLabel.Text = "遥控限幅  " + strength.Value + "%";
            demandLabel.Text = Speed == 0 && Turn == 0 ? "指令已回中" : "速度指令 " + Speed + "    转向指令 " + Turn;
            demandLabel.ForeColor = Speed == 0 && Turn == 0 ? TunerForm.Muted : TunerForm.Accent;
            if (DemandChanged != null)
                DemandChanged(this, EventArgs.Empty);
        }
    }
}
