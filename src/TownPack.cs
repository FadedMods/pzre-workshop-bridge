using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace PzreWorkshopBridge
{
    internal sealed class TownPack
    {
        private static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        private readonly string path;
        private readonly string kind;
        private readonly int version;
        private readonly List<Section> sections = new List<Section>();

        private sealed class Section
        {
            internal string Name;
            internal int Length;
            internal long Offset;
            internal int Type;
        }

        internal byte[] Stamp { get; private set; }
        internal byte[] Against { get; private set; }

        internal TownPack(string path, string kind, int version)
        {
            this.path = path;
            this.kind = kind;
            this.version = version;
            using (var input = new BinaryReader(File.OpenRead(path)))
            {
                int fields;
                if (ReadCount(input, 6) != 55799 || ((fields = ReadCount(input, 5)) != 5 && fields != 6))
                    throw InvalidPack();
                Expect(input, "pz");
                Expect(input, "PZDF");
                Expect(input, "kind");
                Expect(input, kind);
                Expect(input, "stamp");
                Stamp = ReadStamp(input);
                if (fields == 6)
                {
                    Expect(input, "against");
                    Against = ReadStamp(input);
                }
                Expect(input, "version");
                if (ReadCount(input, 0) != version)
                    throw InvalidPack();
                Expect(input, "sections");
                int count = ReadCount(input, 4);
                if (count < 1 || count > 100)
                    throw InvalidPack();
                for (int i = 0; i < count; ++i)
                {
                    if (ReadCount(input, 5) != 2)
                        throw InvalidPack();
                    Expect(input, "len");
                    int length = ReadCount(input, 0);
                    Expect(input, "name");
                    string name = ReadText(input);
                    if (sections.Any(section => section.Name == name))
                        throw InvalidPack();
                    sections.Add(new Section { Name = name, Length = length });
                }
                foreach (var section in sections)
                {
                    int token = input.PeekChar();
                    section.Type = token >> 5;
                    if ((section.Type != 2 && section.Type != 3) || ReadCount(input, section.Type) != section.Length)
                        throw InvalidPack();
                    section.Offset = input.BaseStream.Position;
                    if (section.Length > input.BaseStream.Length - section.Offset)
                        throw InvalidPack();
                    input.BaseStream.Seek(section.Length, SeekOrigin.Current);
                }
                if (input.BaseStream.Position != input.BaseStream.Length)
                    throw InvalidPack();
            }
        }

        private static InvalidDataException InvalidPack()
        {
            return new InvalidDataException("The installed fork has an unsupported town asset archive.");
        }

        private Section Find(string name)
        {
            var section = sections.FirstOrDefault(row => row.Name == name);
            if (section == null)
                throw InvalidPack();
            return section;
        }

        internal int Length(string name)
        {
            return Find(name).Length;
        }

        internal byte[] Read(string name)
        {
            var section = Find(name);
            using (var input = new BinaryReader(File.OpenRead(path)))
            {
                input.BaseStream.Seek(section.Offset, SeekOrigin.Begin);
                byte[] bytes = input.ReadBytes(section.Length);
                if (bytes.Length != section.Length)
                    throw InvalidPack();
                return bytes;
            }
        }

        internal void Write(string output, Dictionary<string, byte[]> replacements,
            Dictionary<string, List<byte[]>> additions)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(output));
            using (var target = new BinaryWriter(File.Create(output)))
            using (var input = File.OpenRead(path))
            {
                var lengths = new Dictionary<string, int>(StringComparer.Ordinal);
                foreach (var section in sections)
                {
                    byte[] replacement;
                    List<byte[]> extra;
                    int length = replacements.TryGetValue(section.Name, out replacement) ? replacement.Length : section.Length;
                    if (additions.TryGetValue(section.Name, out extra))
                        length = checked(length + extra.Sum(bytes => bytes.Length));
                    lengths.Add(section.Name, length);
                }
                WriteCount(target, 6, 55799);
                WriteCount(target, 5, Against == null ? 5 : 6);
                WriteText(target, "pz");
                WriteText(target, "PZDF");
                WriteText(target, "kind");
                WriteText(target, kind);
                WriteText(target, "stamp");
                WriteCount(target, 2, Stamp.Length);
                target.Write(Stamp);
                if (Against != null)
                {
                    WriteText(target, "against");
                    WriteCount(target, 2, Against.Length);
                    target.Write(Against);
                }
                WriteText(target, "version");
                WriteCount(target, 0, version);
                WriteText(target, "sections");
                WriteCount(target, 4, sections.Count);
                foreach (var section in sections)
                {
                    WriteCount(target, 5, 2);
                    WriteText(target, "len");
                    WriteCount(target, 0, lengths[section.Name]);
                    WriteText(target, "name");
                    WriteText(target, section.Name);
                }
                var buffer = new byte[128 * 1024];
                foreach (var section in sections)
                {
                    WriteCount(target, section.Type, lengths[section.Name]);
                    byte[] replacement;
                    if (replacements.TryGetValue(section.Name, out replacement))
                        target.Write(replacement);
                    else
                    {
                        input.Seek(section.Offset, SeekOrigin.Begin);
                        int remaining = section.Length;
                        while (remaining > 0)
                        {
                            int received = input.Read(buffer, 0, Math.Min(remaining, buffer.Length));
                            if (received == 0)
                                throw InvalidPack();
                            target.Write(buffer, 0, received);
                            remaining -= received;
                        }
                    }
                    List<byte[]> extra;
                    if (additions.TryGetValue(section.Name, out extra))
                        foreach (var bytes in extra)
                            target.Write(bytes);
                }
            }
        }

        private static byte[] ReadStamp(BinaryReader input)
        {
            if (ReadCount(input, 2) != 8)
                throw InvalidPack();
            byte[] stamp = input.ReadBytes(8);
            if (stamp.Length != 8)
                throw InvalidPack();
            return stamp;
        }

        private static string ReadText(BinaryReader input)
        {
            int length = ReadCount(input, 3);
            if (length < 1 || length > 48)
                throw InvalidPack();
            byte[] bytes = input.ReadBytes(length);
            if (bytes.Length != length)
                throw InvalidPack();
            return Utf8.GetString(bytes);
        }

        private static void Expect(BinaryReader input, string expected)
        {
            if (ReadText(input) != expected)
                throw InvalidPack();
        }

        private static int ReadCount(BinaryReader input, int type)
        {
            int token = input.ReadByte();
            int extra = token & 31;
            if (token >> 5 != type || extra > 26)
                throw InvalidPack();
            if (extra < 24)
                return extra;
            uint value = 0;
            int bytes = 1 << (extra - 24);
            for (int i = 0; i < bytes; ++i)
                value = (value << 8) | input.ReadByte();
            if (value > int.MaxValue)
                throw InvalidPack();
            return (int)value;
        }

        private static void WriteText(BinaryWriter output, string text)
        {
            byte[] bytes = Utf8.GetBytes(text);
            WriteCount(output, 3, bytes.Length);
            output.Write(bytes);
        }

        private static void WriteCount(BinaryWriter output, int type, int value)
        {
            if (value < 24)
            {
                output.Write((byte)((type << 5) | value));
                return;
            }
            int extra = value <= byte.MaxValue ? 24 : value <= ushort.MaxValue ? 25 : 26;
            output.Write((byte)((type << 5) | extra));
            for (int shift = ((1 << (extra - 24)) - 1) * 8; shift >= 0; shift -= 8)
                output.Write((byte)(value >> shift));
        }
    }
}
