using System;
using System.Globalization;
using System.IO;
using System.Text;

namespace PzreWorkshopBridge
{
    // DirectX .X meshes in their binary form ("xof 0303bin"), rewritten as the equivalent text form.
    // Build 42 loads both forms, so mods ship binary meshes; the stock game's own meshes are all text, and the
    // fork's pzrbak reads only text. Its reader takes numbers, names, strings and braces in order and skips
    // separators, so the text needs every token in the binary stream and nothing more.
    internal static class XBinary
    {
        private static readonly Encoding Latin1 = Encoding.GetEncoding(28591);
        private static readonly string[] Keywords = {
            "WORD", "DWORD", "FLOAT", "DOUBLE", "CHAR", "UCHAR", "SWORD", "SDWORD", "void", "string", "unicode",
            "cstring", "array"
        };

        internal static bool IsBinary(byte[] data)
        {
            return data.Length >= 16 && data[0] == 'x' && data[1] == 'o' && data[2] == 'f' && data[3] == ' ' &&
                data[8] == 'b' && data[9] == 'i' && data[10] == 'n' && data[11] == ' ';
        }

        internal static byte[] ToText(byte[] data)
        {
            if (!IsBinary(data))
                throw new InvalidDataException("Not a binary .X file.");
            bool doubles = Latin1.GetString(data, 12, 4) == "0064";
            var text = new StringBuilder("xof 0303txt 0032\r\n", data.Length * 3);
            int at = 16;
            Func<int, int> need = count =>
            {
                if (count < 0 || at + count > data.Length)
                    throw new InvalidDataException("The binary .X file ends inside a token.");
                int start = at;
                at += count;
                return start;
            };
            Func<uint> dword = () => BitConverter.ToUInt32(data, need(4));
            Func<int> length = () =>
            {
                uint value = dword();
                if (value > int.MaxValue) throw new InvalidDataException("A binary .X length is out of range.");
                return (int)value;
            };
            while (at < data.Length)
            {
                if (data.Length - at < 2)
                    break;
                int token = BitConverter.ToUInt16(data, need(2));
                switch (token)
                {
                    case 1: // name
                    {
                        int count = length();
                        text.Append(Latin1.GetString(data, need(count), count)).Append(' ');
                        break;
                    }
                    case 2: // string, followed by its separator token
                    {
                        int count = length();
                        text.Append('"').Append(Latin1.GetString(data, need(count), count)).Append('"');
                        if (data.Length - at >= 2) need(2);
                        text.Append(";\r\n");
                        break;
                    }
                    case 3: // integer
                        text.Append(dword().ToString(CultureInfo.InvariantCulture)).Append(' ');
                        break;
                    case 5: // GUID
                    {
                        var bytes = new byte[16];
                        Buffer.BlockCopy(data, need(16), bytes, 0, 16);
                        text.Append('<').Append(new Guid(bytes).ToString()).Append(">\r\n");
                        break;
                    }
                    case 6: // integer list
                    {
                        int count = length();
                        for (int index = 0; index < count; ++index)
                            text.Append(dword().ToString(CultureInfo.InvariantCulture)).Append(index + 1 < count ? "," : ";");
                        text.Append("\r\n");
                        break;
                    }
                    case 7: // float list
                    {
                        int count = length();
                        for (int index = 0; index < count; ++index)
                        {
                            double value = doubles ? BitConverter.ToDouble(data, need(8)) : BitConverter.ToSingle(data, need(4));
                            text.Append(Number(value)).Append(index + 1 < count ? "," : ";");
                        }
                        text.Append("\r\n");
                        break;
                    }
                    case 10: text.Append("{\r\n"); break;
                    case 11: text.Append("}\r\n"); break;
                    case 12: text.Append('('); break;
                    case 13: text.Append(')'); break;
                    case 14: text.Append('['); break;
                    case 15: text.Append(']'); break;
                    case 16: text.Append('<'); break;
                    case 17: text.Append('>'); break;
                    case 18: text.Append('.'); break;
                    case 19: text.Append(','); break;
                    case 20: text.Append(";\r\n"); break;
                    case 31: text.Append("template "); break;
                    default:
                        if (token >= 40 && token < 40 + Keywords.Length)
                        {
                            text.Append(Keywords[token - 40]).Append(' ');
                            break;
                        }
                        throw new InvalidDataException("Unknown binary .X token " + token + ".");
                }
            }
            return Latin1.GetBytes(text.ToString());
        }

        private static string Number(double value)
        {
            // Fixed point: the fork's runtime .X reader (the player's body) takes no exponents.
            return ModelTranslate.Number(value);
        }
    }
}
