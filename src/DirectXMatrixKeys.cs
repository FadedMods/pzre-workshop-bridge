using System;
using System.Globalization;
using System.IO;
using System.Numerics;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    internal static class DirectXMatrixKeys
    {
        private static readonly Regex MatrixTrack = new Regex(
            @"\bAnimationKey(?:\s+[A-Za-z0-9_.-]+)?\s*\{\s*[34]\s*;\s*(?<count>\d+)\s*;(?<keys>[^{}]*)\}",
            RegexOptions.CultureInvariant);
        private static readonly Regex Delimiters = new Regex(@"[\s,;]+", RegexOptions.CultureInvariant);
        private static readonly CultureInfo Invariant = CultureInfo.InvariantCulture;

        internal static string Expand(string clip)
        {
            return MatrixTrack.Replace(clip, SplitTrack);
        }

        private static string SplitTrack(Match track)
        {
            int count;
            string[] fields = Delimiters.Split(track.Groups["keys"].Value.Trim(' ', '\t', '\r', '\n', ',', ';'));
            const int fieldsPerKey = 18;
            if (!int.TryParse(track.Groups["count"].Value, NumberStyles.None, Invariant, out count) ||
                count <= 0 || fields.Length % fieldsPerKey != 0 || count != fields.Length / fieldsPerKey)
                throw new InvalidDataException("An animation matrix track has an invalid key count.");

            var rotations = Header("R", 0, count);
            var scales = Header("S", 1, count);
            var translations = Header("T", 2, count);
            var values = new float[16];
            Quaternion previous = Quaternion.Identity;
            for (int index = 0; index < count; index++)
            {
                int start = index * fieldsPerKey;
                string time = fields[start];
                uint ticks;
                if (!uint.TryParse(time, NumberStyles.None, Invariant, out ticks) || fields[start + 1] != "16")
                    throw new InvalidDataException("An animation matrix key has an invalid time or size.");
                for (int value = 0; value < values.Length; value++)
                    if (!float.TryParse(fields[start + 2 + value], NumberStyles.Float, Invariant, out values[value]) ||
                        float.IsNaN(values[value]) || float.IsInfinity(values[value]))
                        throw new InvalidDataException("An animation matrix key has an invalid number.");
                var matrix = new Matrix4x4(
                    values[0], values[1], values[2], values[3],
                    values[4], values[5], values[6], values[7],
                    values[8], values[9], values[10], values[11],
                    values[12], values[13], values[14], values[15]);
                Vector3 scale;
                Quaternion rotation;
                Vector3 translation;
                if (Math.Abs(matrix.M14) > 0.00001f || Math.Abs(matrix.M24) > 0.00001f ||
                    Math.Abs(matrix.M34) > 0.00001f || Math.Abs(matrix.M44 - 1) > 0.00001f ||
                    !Matrix4x4.Decompose(matrix, out scale, out rotation, out translation))
                    throw new InvalidDataException("An animation matrix key does not decompose into affine tracks.");
                if (Quaternion.Dot(previous, rotation) < 0)
                    rotation = Quaternion.Negate(rotation);
                previous = rotation;
                bool last = index == count - 1;
                // A DirectX .x rotation track stores the scalar first and the conjugate of the row-matrix rotation.
                Key(rotations, ticks, last, rotation.W, -rotation.X, -rotation.Y, -rotation.Z);
                Key(scales, ticks, last, scale.X, scale.Y, scale.Z);
                Key(translations, ticks, last, translation.X, translation.Y, translation.Z);
            }
            return rotations.AppendLine("}").Append(scales.AppendLine("}")).Append(translations.Append('}')).ToString();
        }

        private static StringBuilder Header(string name, int kind, int count)
        {
            return new StringBuilder().AppendFormat(Invariant, "AnimationKey {0} {{{1}{2};{1}{3};{1}",
                name, Environment.NewLine, kind, count);
        }

        private static void Key(StringBuilder track, uint time, bool last, params float[] values)
        {
            track.Append(time.ToString(Invariant)).Append(';').Append(values.Length).Append(';');
            for (int index = 0; index < values.Length; index++)
            {
                if (index > 0) track.Append(',');
                track.Append(values[index].ToString("R", Invariant));
            }
            track.AppendLine(last ? ";;;" : ";;,");
        }
    }
}
