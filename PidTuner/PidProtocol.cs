using System;
using System.Globalization;
using System.Text;

namespace BalanceCar.Tuning
{
    internal sealed class PidProtocol
    {
        internal const int LegacyValueCount = 10;
        internal const int AngleTrimIndex = LegacyValueCount;
        internal const int ValueCount = LegacyValueCount + 1;
        internal const double AngleTrimLimit = 20.0;
        private const int MaxPayloadLength = 222;
        private static readonly CultureInfo WireCulture = CultureInfo.InvariantCulture;
        private readonly StringBuilder payload = new StringBuilder(MaxPayloadLength);
        private bool receiving;

        internal static bool TryParseValue(string text, out float value, double limit = 1000000)
        {
            double number;
            value = 0;
            if (!double.TryParse(text, NumberStyles.Float, WireCulture, out number)
                || !(number >= -limit && number <= limit))
                return false;
            value = (float)number;
            return true;
        }

        internal static string Request(int id, float[] values, bool includeAngleTrim = false)
        {
            string requestId = id.ToString(WireCulture);
            string suffix = includeAngleTrim ? "all" : "";
            if (values == null)
                return "[pid,get" + suffix + "," + requestId + "]";

            var frame = new StringBuilder("[pid,set" + suffix + "," + requestId);
            foreach (float value in values)
                frame.Append(',').Append(value.ToString("G9", WireCulture));
            return frame.Append(']').ToString();
        }

        internal void Reset()
        {
            receiving = false;
            payload.Clear();
        }

        internal string[] Push(char character)
        {
            if (character == '[')
            {
                payload.Clear();
                receiving = true;
            }
            else if (receiving && character == ']')
            {
                receiving = false;
                return payload.ToString().Split(',');
            }
            else if (receiving)
            {
                if (character < 32 || character > 126 || payload.Length >= MaxPayloadLength)
                    Reset();
                else
                    payload.Append(character);
            }
            return null;
        }

        internal static bool TryReadReply(string[] fields, int requestId, out float[] values, out string error,
            bool includeAngleTrim = false)
        {
            values = null;
            error = null;
            if (fields == null || fields.Length < 3 || fields[0] != "pid"
                || fields[2] != requestId.ToString(WireCulture))
                return false;

            if (fields[1] == "error" && fields.Length == 4)
            {
                error = fields[3];
                return true;
            }
            int count = includeAngleTrim ? ValueCount : LegacyValueCount;
            if (fields[1] != "ok" || fields.Length != 3 + count)
                return false;

            var parsed = new float[count];
            for (int i = 0; i < parsed.Length; ++i)
                if (!TryParseValue(fields[i + 3], out parsed[i], i == AngleTrimIndex ? AngleTrimLimit : 1000000))
                    return false;

            values = parsed;
            return true;
        }
    }
}
