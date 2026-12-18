using System;
using System.IO.Ports;

namespace BalanceCar.Tuning
{
    internal interface IPidConnection : IDisposable
    {
        string Name { get; }
        void Write(string frame);
        string ReadAvailable();
    }

    internal sealed class SerialPidConnection : IPidConnection
    {
        private readonly SerialPort port;

        internal SerialPidConnection(string name)
        {
            port = new SerialPort(name, 9600, Parity.None, 8, StopBits.One) { WriteTimeout = 500 };
            try { port.Open(); }
            catch { port.Dispose(); throw; }
        }

        public string Name { get { return port.PortName; } }
        public void Write(string frame) { port.Write(frame); }
        public string ReadAvailable() { return port.ReadExisting(); }
        public void Dispose() { port.Dispose(); }
    }
}
