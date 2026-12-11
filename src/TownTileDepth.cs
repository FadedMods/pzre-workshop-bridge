using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;

namespace PzreWorkshopBridge
{
    internal sealed class TownTileDepth
    {
        internal const string AssignmentFile = "tileDepthTextureAssignments.txt";
        private const string Prefix = "DEPTH_";
        private const int TileWidth = 128;
        private const int TileHeight = 256;
        private static readonly byte[] FloorClamp = FloorDepth();
        private readonly Dictionary<string, string> sheets = new Dictionary<string, string>(StringComparer.Ordinal);
        private readonly Dictionary<string, string> assignments = new Dictionary<string, string>(StringComparer.Ordinal);
        private readonly HashSet<string> modSheets = new HashSet<string>(StringComparer.Ordinal);
        private readonly HashSet<string> modAssignments = new HashSet<string>(StringComparer.Ordinal);
        private readonly Dictionary<string, Sheet> loaded = new Dictionary<string, Sheet>(StringComparer.OrdinalIgnoreCase);
        private readonly List<string> assignmentInputs = new List<string>();

        private sealed class Sheet
        {
            internal int Width;
            internal int Height;
            internal byte[] Depth;
            internal readonly Dictionary<int, bool> Nonempty = new Dictionary<int, bool>();
        }

        internal TownTileDepth(string media, IEnumerable<string> workshopSheets, IEnumerable<string> workshopAssignments)
        {
            if (media != null)
            {
                string directory = Path.Combine(media, "depthmaps");
                if (Directory.Exists(directory))
                    foreach (string path in Directory.EnumerateFiles(directory, "*.png"))
                        RegisterSheet(path, false);
                string file = Path.Combine(media, AssignmentFile);
                if (File.Exists(file))
                    RegisterAssignments(file, false);
            }
            foreach (string path in workshopSheets)
                RegisterSheet(path, true);
            foreach (string path in workshopAssignments)
                RegisterAssignments(path, true);
        }

        internal static bool SheetInput(string relative)
        {
            return relative.StartsWith(@"depthmaps\", StringComparison.OrdinalIgnoreCase) &&
                SheetName(Path.GetFileName(relative)) != null;
        }

        private static string SheetName(string file)
        {
            if (!file.StartsWith(Prefix, StringComparison.OrdinalIgnoreCase) ||
                !file.EndsWith(".png", StringComparison.OrdinalIgnoreCase))
                return null;
            string name = file.Substring(Prefix.Length, file.Length - Prefix.Length - 4);
            return WorkshopTiles.SpriteName(name) ? name : null;
        }

        private void RegisterSheet(string path, bool workshop)
        {
            string name = SheetName(Path.GetFileName(path));
            if (name == null)
                return;
            sheets[name] = path;
            if (workshop)
                modSheets.Add(name);
        }

        private void RegisterAssignments(string path, bool workshop)
        {
            foreach (string line in File.ReadLines(path))
            {
                string value = line;
                int comment = value.IndexOf("//", StringComparison.Ordinal);
                if (comment >= 0)
                    value = value.Substring(0, comment);
                int split = value.IndexOf('=');
                if (split < 1)
                    continue;
                string name = value.Substring(0, split).Trim();
                string target = value.Substring(split + 1).Trim().TrimEnd(',').Trim();
                if (!WorkshopTiles.SpriteName(name) || !WorkshopTiles.SpriteName(target) || name == "VERSION")
                    continue;
                assignments[name] = target;
                if (workshop)
                    modAssignments.Add(name);
            }
            assignmentInputs.Add(path);
        }

        private static bool TileReference(string name, out string sheet, out int index)
        {
            int split = name.LastIndexOf('_');
            sheet = split > 0 ? name.Substring(0, split) : "";
            index = 0;
            return split > 0 && int.TryParse(name.Substring(split + 1), NumberStyles.None,
                CultureInfo.InvariantCulture, out index);
        }

        internal bool HasOverride(string name)
        {
            if (modAssignments.Contains(name))
                return true;
            string target;
            return IsModSheet(name) || (assignments.TryGetValue(name, out target) && IsModSheet(target));
        }

        private bool IsModSheet(string name)
        {
            string sheet;
            int index;
            return TileReference(name, out sheet, out index) && modSheets.Contains(sheet);
        }

        internal IEnumerable<string> Inputs(IEnumerable<string> names, bool neededFloorPreset)
        {
            foreach (string path in assignmentInputs)
                yield return path;
            foreach (string name in names)
            {
                string sheet, path, alias;
                int index;
                if (TileReference(name, out sheet, out index) && sheets.TryGetValue(sheet, out path))
                    yield return path;
                if (assignments.TryGetValue(name, out alias) && TileReference(alias, out sheet, out index) &&
                    sheets.TryGetValue(sheet, out path))
                    yield return path;
            }
            string preset;
            if (neededFloorPreset && sheets.TryGetValue("preset_depthmaps_01", out preset))
                yield return preset;
        }

        internal bool Draw(string name, bool floor, byte[] page, int pageWidth, int pageHeight,
            int x, int y, int width, int height, int trimX, int trimY, bool gutter)
        {
            string alternate;
            Sheet source;
            int sx, sy;
            if (!Find(name, out source, out sx, out sy) &&
                (!assignments.TryGetValue(name, out alternate) || !Find(alternate, out source, out sx, out sy)) &&
                (!floor || !Find("preset_depthmaps_01_0", out source, out sx, out sy)))
                return false;
            int border = gutter ? 1 : 0;
            int column = Math.Max(-border, Math.Max(-x, -trimX));
            int row = Math.Max(-border, Math.Max(-y, -trimY));
            int lastColumn = Math.Min(width + border, Math.Min(pageWidth - x, TileWidth - trimX));
            int lastRow = Math.Min(height + border, Math.Min(pageHeight - y, TileHeight - trimY));
            if (column >= lastColumn || row >= lastRow)
                return false;
            for (int dy = row; dy < lastRow; ++dy)
                Buffer.BlockCopy(source.Depth, (sy + trimY + dy) * source.Width + sx + trimX + column,
                    page, (y + dy) * pageWidth + x + column, lastColumn - column);
            return true;
        }

        private bool Find(string name, out Sheet sheet, out int x, out int y)
        {
            string prefix, path;
            int index;
            sheet = null;
            x = y = 0;
            if (!TileReference(name, out prefix, out index) || !sheets.TryGetValue(prefix, out path))
                return false;
            if (!loaded.TryGetValue(path, out sheet))
            {
                sheet = Decode(path, prefix.StartsWith("roofs_", StringComparison.Ordinal));
                loaded.Add(path, sheet);
            }
            int columns = prefix == "whole_tile" ? 1 : 8;
            if (index / columns >= sheet.Height / TileHeight || index % columns >= sheet.Width / TileWidth)
                return false;
            x = (index % columns) * TileWidth;
            y = (index / columns) * TileHeight;
            bool nonempty;
            if (sheet.Nonempty.TryGetValue(index, out nonempty))
                return nonempty;
            for (int row = 0; row < TileHeight && !nonempty; ++row)
                for (int col = 0; col < TileWidth && !nonempty; ++col)
                    nonempty = sheet.Depth[(y + row) * sheet.Width + x + col] != 0;
            sheet.Nonempty.Add(index, nonempty);
            return nonempty;
        }

        private static Sheet Decode(string path, bool roof)
        {
            using (var source = new Bitmap(path))
            {
                var area = new Rectangle(0, 0, source.Width, source.Height);
                if (source.Width < TileWidth || source.Height < TileHeight || (long)source.Width * source.Height > 64L * 1024 * 1024)
                    throw new InvalidDataException("Unsupported Workshop depth sheet dimensions.");
                var result = new Sheet { Width = source.Width, Height = source.Height, Depth = new byte[source.Width * source.Height] };
                var locked = source.LockBits(area, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                try
                {
                    var rgba = new byte[source.Width * 4];
                    for (int y = 0; y < source.Height; ++y)
                    {
                        Marshal.Copy(IntPtr.Add(locked.Scan0, y * locked.Stride), rgba, 0, rgba.Length);
                        int clamp = !roof && y % TileHeight < 64 ? (y % TileHeight) * TileWidth : -1;
                        for (int x = 0; x < source.Width; ++x)
                        {
                            if (rgba[x * 4 + 3] == 0)
                                continue;
                            int floor = clamp < 0 ? 0 : FloorClamp[clamp + x % TileWidth];
                            result.Depth[y * source.Width + x] = (byte)Math.Max(1, Math.Max(rgba[x * 4], floor));
                        }
                    }
                }
                finally
                {
                    source.UnlockBits(locked);
                }
                return result;
            }
        }

        private static byte[] FloorDepth()
        {
            var clamp = new byte[TileWidth * 64];
            for (int y = 0; y < 64; ++y)
            {
                double center = y + 0.5;
                double width = 2 * Math.Min(center, 64 - center);
                for (int x = 0; x < TileWidth; ++x)
                    if (Math.Abs(x + 0.5 - 64) <= width)
                        clamp[y * TileWidth + x] = (byte)Math.Round((0.5 - center / 128.0) * 255.0 + 3,
                            MidpointRounding.AwayFromZero);
            }
            return clamp;
        }

        internal static byte[] Compress(byte[] bytes)
        {
            using (var output = new MemoryStream())
            {
                output.WriteByte(0x78);
                output.WriteByte(0x9c);
                using (var compressed = new DeflateStream(output, CompressionLevel.Optimal, true))
                    compressed.Write(bytes, 0, bytes.Length);
                uint adler = Checksum(bytes);
                for (int shift = 24; shift >= 0; shift -= 8)
                    output.WriteByte((byte)(adler >> shift));
                return output.ToArray();
            }
        }

        internal static byte[] Decompress(byte[] bytes, int size)
        {
            if (bytes.Length < 6 || (bytes[0] & 15) != 8 || ((bytes[0] << 8) + bytes[1]) % 31 != 0 || (bytes[1] & 32) != 0)
                throw new InvalidDataException("The native town depth page has an unsupported zlib header.");
            var raw = new byte[size];
            using (var input = new MemoryStream(bytes, 2, bytes.Length - 6, false))
            using (var compressed = new DeflateStream(input, CompressionMode.Decompress))
            {
                for (int offset = 0; offset < raw.Length;)
                {
                    int received = compressed.Read(raw, offset, raw.Length - offset);
                    if (received == 0)
                        throw new InvalidDataException("The native town depth page is incomplete.");
                    offset += received;
                }
                if (compressed.ReadByte() != -1)
                    throw new InvalidDataException("The native town depth page has an unexpected size.");
            }
            uint actual = 0;
            for (int i = bytes.Length - 4; i < bytes.Length; ++i)
                actual = (actual << 8) | bytes[i];
            if (Checksum(raw) != actual)
                throw new InvalidDataException("The native town depth page does not match its checksum.");
            return raw;
        }

        private static uint Checksum(byte[] bytes)
        {
            const uint Modulo = 65521;
            uint a = 1;
            uint b = 0;
            foreach (byte value in bytes)
            {
                a += value;
                if (a >= Modulo)
                    a -= Modulo;
                b += a;
                if (b >= Modulo)
                    b -= Modulo;
            }
            return (b << 16) | a;
        }
    }
}
