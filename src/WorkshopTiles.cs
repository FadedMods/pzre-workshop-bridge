using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

namespace PzreWorkshopBridge
{
    internal static class WorkshopTiles
    {
        private static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        private static readonly Encoding TileStrings = Encoding.GetEncoding(28591);
        private static readonly CultureInfo Culture = CultureInfo.InvariantCulture;
        private const uint PackMagic = 0x4b505a50;
        private const uint DefinitionsMagic = 0x66656474;
        private const uint PackPageEnd = 0xdeadbeef;

        internal sealed class Page
        {
            internal string Path;
            internal long Offset;
            internal int Size;
            internal int Width;
            internal int Height;

            internal byte[] ReadPng()
            {
                using (var input = new BinaryReader(File.OpenRead(Path)))
                {
                    input.BaseStream.Seek(Offset, SeekOrigin.Begin);
                    byte[] bytes = input.ReadBytes(Size);
                    if (bytes.Length != Size)
                        throw InvalidAsset();
                    return bytes;
                }
            }
        }

        internal sealed class Region
        {
            internal Page Page;
            internal int X;
            internal int Y;
            internal int Width;
            internal int Height;
            internal int OffsetX;
            internal int OffsetY;
            internal int OriginalWidth;
            internal int OriginalHeight;
            internal int Scale;
        }

        internal static bool SpriteName(string text)
        {
            if (string.IsNullOrEmpty(text) || text.Length > 256)
                return false;
            foreach (char c in text)
                if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
                    c != '_' && c != '-' && c != '.')
                    return false;
            return true;
        }

        internal static void ReadDefinitions(string path, Dictionary<string, Dictionary<string, string>> tiles)
        {
            var incoming = new Dictionary<string, Dictionary<string, string>>(StringComparer.Ordinal);
            if (path.EndsWith(".tiles.txt", StringComparison.OrdinalIgnoreCase))
                ReadTextDefinitions(path, incoming);
            else
                ReadBinaryDefinitions(path, incoming);
            foreach (var tile in incoming)
                tiles[tile.Key] = tile.Value;
        }

        private static void ReadBinaryDefinitions(string path, Dictionary<string, Dictionary<string, string>> tiles)
        {
            using (var input = new BinaryReader(File.OpenRead(path)))
            {
                if (input.ReadUInt32() != DefinitionsMagic || input.ReadInt32() != 1)
                    throw InvalidAsset();
                int sheets = Between(input.ReadInt32(), 0, 20000);
                for (int sheet = 0; sheet < sheets; ++sheet)
                {
                    string name = ReadLine(input);
                    ReadLine(input); // Source sheet image filename.
                    int width = Between(input.ReadInt32(), 1, 65535);
                    int height = Between(input.ReadInt32(), 1, 65535);
                    input.ReadInt32(); // Stock tile-definition package index.
                    int count = Between(input.ReadInt32(), 0, 65535);
                    if (!SpriteName(name) || count > (long)width * height)
                        throw InvalidAsset();
                    for (int id = 0; id < count; ++id)
                    {
                        int properties = Between(input.ReadInt32(), 0, 1024);
                        var values = new Dictionary<string, string>(StringComparer.Ordinal);
                        for (int k = 0; k < properties; ++k)
                        {
                            string key = ReadLine(input);
                            string value = ReadLine(input);
                            if (key.Length > 0)
                                values[key] = value;
                        }
                        tiles[name + "_" + id.ToString(Culture)] = values;
                    }
                }
                if (input.BaseStream.Position != input.BaseStream.Length)
                    throw InvalidAsset();
            }
        }

        private static void ReadTextDefinitions(string path, Dictionary<string, Dictionary<string, string>> tiles)
        {
            string next = null;
            Dictionary<string, string> tile = null;
            foreach (string line in File.ReadLines(path, Utf8))
            {
                string value = line.Trim();
                if (value.StartsWith("// ", StringComparison.Ordinal))
                    next = value.Substring(3).Trim();
                else if (value == "tile" && SpriteName(next))
                {
                    tile = new Dictionary<string, string>(StringComparer.Ordinal);
                    tiles[next] = tile;
                    next = null;
                }
                else if (value == "}")
                    tile = null;
                else if (tile != null)
                {
                    int at = value.IndexOf('=');
                    if (at < 0)
                        continue;
                    string key = value.Substring(0, at).Trim();
                    if (key.Length > 0 && key != "xy")
                        tile[key] = value.Substring(at + 1).Trim();
                }
            }
            if (tiles.Count == 0)
                throw InvalidAsset();
        }

        internal static void ReadTexturePack(string path, ISet<string> tiles, Dictionary<string, Region> result)
        {
            var incoming = new Dictionary<string, Region>(StringComparer.Ordinal);
            using (var input = new BinaryReader(File.OpenRead(path)))
            {
                uint prefix = input.ReadUInt32();
                bool modern = prefix == PackMagic;
                if (modern && input.ReadInt32() != 1)
                    throw InvalidAsset();
                int count = Between(modern ? input.ReadInt32() : checked((int)prefix), 0, 4096);
                for (int index = 0; index < count; ++index)
                {
                    ReadString(input); // Pack page name, distinct from the tile names.
                    int size = Between(input.ReadInt32(), 0, 100000);
                    Between(input.ReadInt32(), 0, 1); // The PNG carries the actual alpha channel.
                    var page = new Page { Path = path };
                    var local = new Dictionary<string, Region>(StringComparer.Ordinal);
                    for (int i = 0; i < size; ++i)
                    {
                        string name = ReadString(input);
                        var region = new Region {
                            Page = page, X = input.ReadInt32(), Y = input.ReadInt32(),
                            Width = input.ReadInt32(), Height = input.ReadInt32(),
                            OffsetX = input.ReadInt32(), OffsetY = input.ReadInt32(),
                            OriginalWidth = input.ReadInt32(), OriginalHeight = input.ReadInt32()
                        };
                        if (tiles.Contains(name))
                            local[name] = region;
                    }
                    ReadPng(input, page, modern);
                    foreach (var entry in local)
                    {
                        var region = entry.Value;
                        region.Scale = region.OriginalWidth == 64 && region.OriginalHeight == 128 ? 2 : 1;
                        if (ValidRegion(region))
                            KeepBest(incoming, entry.Key, region);
                    }
                }
                if (input.BaseStream.Position != input.BaseStream.Length)
                    throw InvalidAsset();
            }
            foreach (var entry in incoming)
                KeepBest(result, entry.Key, entry.Value);
        }

        private static void KeepBest(Dictionary<string, Region> regions, string name, Region region)
        {
            Region previous;
            if (!regions.TryGetValue(name, out previous) || region.Scale <= previous.Scale)
                regions[name] = region;
        }

        private static bool ValidRegion(Region region)
        {
            return region.X >= 0 && region.Y >= 0 && region.Width > 0 && region.Height > 0 &&
                region.Width <= region.Page.Width - region.X && region.Height <= region.Page.Height - region.Y &&
                region.OffsetX >= short.MinValue / region.Scale && region.OffsetX <= short.MaxValue / region.Scale &&
                region.OffsetY >= short.MinValue / region.Scale && region.OffsetY <= short.MaxValue / region.Scale &&
                region.OriginalWidth > 0 && region.OriginalWidth <= ushort.MaxValue / region.Scale &&
                region.OriginalHeight > 0 && region.OriginalHeight <= ushort.MaxValue / region.Scale;
        }

        private static void ReadPng(BinaryReader input, Page page, bool modern)
        {
            int declared = modern ? Between(input.ReadInt32(), 33, 64 * 1024 * 1024) : 0;
            page.Offset = input.BaseStream.Position;
            if (input.ReadUInt64() != 0x0a1a0a0d474e5089UL || ReadBigEndian(input) != 13 || input.ReadUInt32() != 0x52444849)
                throw InvalidAsset();
            page.Width = Between(checked((int)ReadBigEndian(input)), 1, 8192);
            page.Height = Between(checked((int)ReadBigEndian(input)), 1, 8192);
            input.BaseStream.Seek(9, SeekOrigin.Current); // Remaining IHDR fields and CRC.
            if (modern)
            {
                if (declared > input.BaseStream.Length - page.Offset)
                    throw InvalidAsset();
                page.Size = declared;
                input.BaseStream.Seek(page.Offset + declared, SeekOrigin.Begin);
                return;
            }
            while (true)
            {
                uint payload = ReadBigEndian(input);
                uint type = input.ReadUInt32();
                if (payload > input.BaseStream.Length - input.BaseStream.Position - 4 ||
                    input.BaseStream.Position - page.Offset + payload > 64L * 1024 * 1024)
                    throw InvalidAsset();
                input.BaseStream.Seek(payload + 4L, SeekOrigin.Current);
                if (type == 0x444e4549 && payload == 0) // IEND
                    break;
            }
            page.Size = checked((int)(input.BaseStream.Position - page.Offset));
            if (input.ReadUInt32() != PackPageEnd)
                throw InvalidAsset();
        }

        private static string ReadString(BinaryReader input)
        {
            int length = Between(input.ReadInt32(), 0, 1024);
            byte[] value = input.ReadBytes(length);
            if (value.Length != length)
                throw InvalidAsset();
            return Utf8.GetString(value);
        }

        private static string ReadLine(BinaryReader input)
        {
            var value = new List<byte>();
            while (value.Count < 4096)
            {
                byte c = input.ReadByte();
                if (c == '\n')
                    return TileStrings.GetString(value.ToArray()).TrimEnd('\r');
                value.Add(c);
            }
            throw InvalidAsset();
        }

        private static uint ReadBigEndian(BinaryReader input)
        {
            uint value = 0;
            for (int i = 0; i < 4; ++i)
                value = (value << 8) | input.ReadByte();
            return value;
        }

        private static int Between(int value, int minimum, int maximum)
        {
            if (value < minimum || value > maximum)
                throw InvalidAsset();
            return value;
        }

        private static InvalidDataException InvalidAsset()
        {
            return new InvalidDataException("The Workshop tile definition or texture page is unsupported.");
        }
    }
}
