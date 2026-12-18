using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;

namespace BalanceCar.Tuning
{
    internal sealed class BluetoothPidConnection : IPidConnection
    {
        private readonly Socket socket;
        private readonly byte[] buffer = new byte[512];

        internal BluetoothPidConnection(Socket connectedSocket, string name)
        {
            socket = connectedSocket;
            Name = name;
        }

        public string Name { get; private set; }

        public void Write(string frame)
        {
            byte[] data = Encoding.ASCII.GetBytes(frame);
            for (int offset = 0; offset < data.Length; )
            {
                int sent = socket.Send(data, offset, data.Length - offset, SocketFlags.None);
                if (sent == 0)
                    throw new IOException("蓝牙串口已断开。");
                offset += sent;
            }
        }

        public string ReadAvailable()
        {
            if (!socket.Poll(0, SelectMode.SelectRead))
                return String.Empty;
            int count = socket.Receive(buffer, SocketFlags.None);
            if (count == 0)
                throw new IOException("蓝牙串口已断开。");
            return Encoding.ASCII.GetString(buffer, 0, count);
        }

        public void Dispose() { socket.Dispose(); }
    }

    internal sealed class ClassicBluetoothDevice
    {
        private const int NoMoreItems = 259;
        private const int BluetoothAddressFamily = 32;
        private const int RfcommProtocol = 3;
        private readonly DeviceInfo info;

        private ClassicBluetoothDevice(DeviceInfo info)
        {
            this.info = info;
            Name = String.IsNullOrWhiteSpace(info.Name) ? "未知设备" : info.Name.Trim();
            string compactName = Name.Replace("-", "").Replace(" ", "");
            IsHc05 = compactName.StartsWith("HC05", StringComparison.OrdinalIgnoreCase)
                || Name.Equals("H-C-2010-06-01", StringComparison.OrdinalIgnoreCase);
        }

        internal string Name { get; private set; }
        internal bool IsHc05 { get; private set; }
        internal bool IsPaired { get { return info.Authenticated != 0; } }
        internal ulong Address { get { return info.Address; } }

        public override string ToString()
        {
            return Name + "  " + Address.ToString("X12", CultureInfo.InvariantCulture)
                + (IsPaired ? "  已配对" : "");
        }

        internal static ClassicBluetoothDevice[] Scan()
        {
            var search = new SearchParameters {
                Size = (uint)Marshal.SizeOf(typeof(SearchParameters)),
                Authenticated = 1, Unknown = 1, Connected = 1, Inquiry = 1, Timeout = 6
            };
            var info = new DeviceInfo { Size = (uint)Marshal.SizeOf(typeof(DeviceInfo)) };
            IntPtr handle = BluetoothFindFirstDevice(ref search, ref info);
            if (handle == IntPtr.Zero)
            {
                int error = Marshal.GetLastWin32Error();
                if (error == NoMoreItems)
                    return new ClassicBluetoothDevice[0];
                throw new Win32Exception(error);
            }

            var devices = new Dictionary<ulong, ClassicBluetoothDevice>();
            try
            {
                do
                {
                    if (info.Address != 0)
                        devices[info.Address] = new ClassicBluetoothDevice(info);
                } while (BluetoothFindNextDevice(handle, ref info));

                int error = Marshal.GetLastWin32Error();
                if (error != NoMoreItems)
                    throw new Win32Exception(error);
            }
            finally { BluetoothFindDeviceClose(handle); }

            return devices.Values.OrderByDescending(device => device.IsHc05)
                .ThenBy(device => device.Name).ThenBy(device => device.Address).ToArray();
        }

        internal IPidConnection Connect(string pin)
        {
            // The scan is a snapshot. Refresh Windows' pairing state before using a PIN.
            DeviceInfo target = info;
            BluetoothGetDeviceInfo(IntPtr.Zero, ref target);
            if (target.Authenticated == 0)
            {
                uint result = BluetoothAuthenticateDevice(IntPtr.Zero, IntPtr.Zero, ref target, pin, (uint)pin.Length);
                if (result != 0 && result != NoMoreItems)
                    throw new IOException("配对失败。请检查 PIN（常见为 1234 或 0000），并断开手机连接。",
                        new Win32Exception((int)result));
            }

            // An RFCOMM stream uses the remote Serial Port service UUID to resolve its channel.
            Socket socket = new Socket((AddressFamily)BluetoothAddressFamily, SocketType.Stream, (ProtocolType)RfcommProtocol);
            try
            {
                socket.Connect(new SerialPortEndpoint(Address));
                socket.SendTimeout = 500;
                socket.ReceiveTimeout = 500;
                return new BluetoothPidConnection(socket, Name);
            }
            catch { socket.Dispose(); throw; }
        }

        internal sealed class SerialPortEndpoint : EndPoint
        {
            private static readonly Guid SerialPortService = new Guid("00001101-0000-1000-8000-00805f9b34fb");
            private readonly ulong address;

            internal SerialPortEndpoint(ulong address) { this.address = address; }
            public override AddressFamily AddressFamily { get { return (AddressFamily)BluetoothAddressFamily; } }

            public override SocketAddress Serialize()
            {
                // SOCKADDR_BTH is packed: family (2), address (8), GUID (16), channel (4).
                var endpoint = new SocketAddress(AddressFamily, 30);
                for (int i = 0; i < 8; ++i)
                    endpoint[2 + i] = (byte)(address >> (8 * i));
                byte[] service = SerialPortService.ToByteArray();
                for (int i = 0; i < service.Length; ++i)
                    endpoint[10 + i] = service[i];
                return endpoint;
            }
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct SearchParameters
        {
            internal uint Size;
            internal int Authenticated, Remembered, Unknown, Connected, Inquiry;
            internal byte Timeout;
            internal IntPtr Radio;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct SystemTime
        {
            internal ushort Year, Month, DayOfWeek, Day, Hour, Minute, Second, Milliseconds;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        private struct DeviceInfo
        {
            internal uint Size;
            internal ulong Address;
            internal uint ClassOfDevice;
            internal int Connected, Remembered, Authenticated;
            internal SystemTime LastSeen, LastUsed;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 248)]
            internal string Name;
        }

        [DllImport("bthprops.cpl", ExactSpelling = true, SetLastError = true)]
        private static extern IntPtr BluetoothFindFirstDevice(ref SearchParameters search, ref DeviceInfo device);

        [DllImport("bthprops.cpl", ExactSpelling = true, SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool BluetoothFindNextDevice(IntPtr handle, ref DeviceInfo device);

        [DllImport("bthprops.cpl", ExactSpelling = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool BluetoothFindDeviceClose(IntPtr handle);

        [DllImport("bthprops.cpl", ExactSpelling = true)]
        private static extern uint BluetoothGetDeviceInfo(IntPtr radio, ref DeviceInfo device);

        [DllImport("bthprops.cpl", ExactSpelling = true, CharSet = CharSet.Unicode)]
        private static extern uint BluetoothAuthenticateDevice(IntPtr parent, IntPtr radio, ref DeviceInfo device,
            string passkey, uint passkeyLength);
    }
}
