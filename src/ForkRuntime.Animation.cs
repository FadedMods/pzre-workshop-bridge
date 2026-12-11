using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;

namespace PzreWorkshopBridge
{
    internal sealed partial class ForkRuntime
    {
        private sealed class InlineRewrite
        {
            private readonly int start;
            private readonly int length;
            private readonly string originalSha256;
            private readonly string beforeCall;
            private readonly string afterCall;
            private readonly int unsetTarget;
            private readonly string afterBranch;

            internal InlineRewrite(int start, int end, string originalSha256, string beforeCall, string afterCall = null,
                int unsetTarget = 0, string afterBranch = "")
            {
                this.start = start;
                length = end - start;
                this.originalSha256 = originalSha256;
                this.beforeCall = beforeCall;
                this.afterCall = afterCall;
                this.unsetTarget = unsetTarget;
                this.afterBranch = afterBranch;
            }

            internal void Apply(byte[] image, int sections, int count, int stub)
            {
                int offset = Offset(image, sections, count, start);
                using (var sha = SHA256.Create())
                {
                    string hash = BitConverter.ToString(sha.ComputeHash(image, offset, length)).Replace("-", "");
                    if (!hash.Equals(originalSha256, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("The pinned animation code differs at RVA 0x" + start.ToString("x8") + ".");
                }

                using (var buffer = new MemoryStream())
                using (var code = new BinaryWriter(buffer))
                {
                    EmitHex(code, beforeCall);
                    if (afterCall != null)
                    {
                        code.Write((byte)0xe8);
                        code.Write(stub - (start + (int)buffer.Position + 4));
                        EmitHex(code, afterCall);
                    }
                    if (unsetTarget != 0)
                    {
                        code.Write((byte)0x0f);
                        code.Write((byte)0x84);
                        code.Write(unsetTarget - (start + (int)buffer.Position + 4));
                        EmitHex(code, afterBranch);
                    }
                    if (buffer.Length > length)
                        throw new InvalidDataException("The animation binding exceeds its instruction window.");
                    while (buffer.Length < length) code.Write((byte)0x90);
                    Buffer.BlockCopy(buffer.GetBuffer(), 0, image, offset, length);
                }
            }

            private static void EmitHex(BinaryWriter code, string bytes)
            {
                for (int i = 0; i < bytes.Length; i += 2)
                    code.Write(Convert.ToByte(bytes.Substring(i, 2), 16));
            }
        }

        private static void AddEf4AnimationRows(ICollection<ImportHook> imports)
        {
            // The original calls reserve x64 shadow space. Each binding keeps the native
            // conversion and empty-value branch, replacing the physical-array address calculation.
            imports.Add(new ImportHook("PzreEf4ReadAnimationRow", new[] {
                // Node condition. Save context in RDI and keep the resolved row in R14.
                new InlineRewrite(0xfe066, 0xfe0c7, "db0fb9f0b32a31fbf3f14baf0387adeb3e46888fa28194e1396e648d94c42742",
                    "4c89c74c89ca", "4989c641803e00", 0xfe107),
                new InlineRewrite(0xfe0d5, 0xfe0dd, "e44065ac9fdc2a0d8f5f81d3fc5dc60e41219800529fd8122c2b4a7cdcc7f0c5",
                    "4c89f1"),
                // Numeric value and state speed. The native float fallback and speed group stay in place.
                new InlineRewrite(0xfe73a, 0xfe7a2, "ced5dc883de524242c3483e85b7ac5641866987f612eb8f2b766a18d30e15a17",
                    "4c89ce", "4889c3803b00", 0xfe7bb),
                new InlineRewrite(0xfe807, 0xfe866, "42e0a0d3925491d237834aa94663f64cf41af124671601c5a5d94847df011141",
                    "4889f94c89f2", "4989c741803f00", 0xfe87b),
                // Action value conversion. Preserve the output and Odin context in RSI and RDI.
                new InlineRewrite(0xffb53, 0xffb8e, "dbd6736536e0438d7c5e5b6ce2f6639180f5bd66d09d997abfbfbcf4b4bd93c4",
                    "4c89cf4889d14c89c2", "4989c6410fb606"),
                // Child-action admissibility uses the engine's normal value-to-bool conversion.
                new InlineRewrite(0x1030e7, 0x103118, "2fa8d89c87db3e78995558a38ea3a875c8a1b2a9cc86b505064b35cfe72a3fd0",
                    "488b4c24704c89ca", "4889c1"),
                // Inlined numeric reads for blend X, blend Y and a transition's speed weight.
                new InlineRewrite(0x111552, 0x1115b6, "ac925c2e9cbf184183db663c57eecee7dd299e9dd76b2c417bd8ad1438e07c09",
                    "4889d94889fa", "450f57c0803800", 0x1115c2, "4889c1"),
                new InlineRewrite(0x1115d2, 0x111630, "8f8eb2333b1ceb2248ed26d99f8f584cd7a50951437fc0ee83f06da72352fb0b",
                    "4889d94889fa", "803800", 0x1112d0, "4889c1"),
                new InlineRewrite(0x111649, 0x1116a7, "70ace896e93e81878ed95fd97b7e16c432ec2e78acde10bc8eb884530a3609eb",
                    "4889d94889fa", "410f28c2803800", 0x1116b9, "4889c1")
            }));
            // The event assigns an interned parameter or zeroes the current value while retaining its kind.
            imports.Add(new ImportHook("PzreEf4SetAnimationRow", new[] {
                new InlineRewrite(0x100926, 0x100964, "14a90fdea9db4c9d173df98d9bfd07e831a98a59b466fc57f44411953c2efd15",
                    "4889f14c89ca450fb74424184989f9", "")
            }));
            imports.Add(new ImportHook("PzreEf4ClearAnimationRow", new[] {
                new InlineRewrite(0x100c59, 0x100c96, "d7e667bb579249296490e5eac400869c12ddc399b9443321ca26ebd6e39f2496",
                    "4889f14c89ca", "")
            }));
        }
    }
}
