using System;

namespace PzreWorkshopBridge
{
    internal static class BakeProgress
    {
        internal static event Action<string, double?> Updated;

        internal static void Report(string message, double? fraction = null)
        {
            var handler = Updated;
            if (handler == null) return;
            double? clamped = fraction.HasValue
                ? Math.Max(0.0, Math.Min(1.0, fraction.Value))
                : (double?)null;
            try { handler(message ?? "", clamped); } catch { }
        }

        internal static void Clear()
        {
            var handler = Updated;
            if (handler == null) return;
            try { handler(null, null); } catch { }
        }

        internal static string FormatDuration(TimeSpan elapsed)
        {
            if (elapsed.TotalSeconds < 1) return "0s";
            if (elapsed.TotalMinutes < 1) return ((int)elapsed.TotalSeconds) + "s";
            if (elapsed.TotalHours < 1)
                return ((int)elapsed.TotalMinutes) + "m " + elapsed.Seconds.ToString("D2") + "s";
            return ((int)elapsed.TotalHours) + "h " + elapsed.Minutes.ToString("D2") + "m";
        }
    }
}
