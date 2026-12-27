using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;

namespace PzreWorkshopBridge
{
    // Rewrites PhysicalStorageBuffer aggregate struct OpLoad + OpCompositeExtract sequences
    // into per-member OpAccessChain + OpLoad with gcd(origAlign, memberOffset) alignment.
    // Fixes AMD Vega / Ryzen 4000-5000 iGPU startup crashes (VK_ERROR_UNKNOWN at gpu_impl.odin
    // and amdvlk64.dll null-read) without modifying the fork's original spv/ directory.
    internal static class SafeVulkanShaders
    {
        private const uint SpvMagic = 0x07230203u;
        private const ushort OpName = 5;
        private const ushort OpMemberName = 6;
        private const ushort OpTypeInt = 21;
        private const ushort OpTypeStruct = 30;
        private const ushort OpTypePointer = 32;
        private const ushort OpConstant = 43;
        private const ushort OpFunction = 54;
        private const ushort OpLoad = 61;
        private const ushort OpAccessChain = 65;
        private const ushort OpInBoundsAccessChain = 66;
        private const ushort OpDecorate = 71;
        private const ushort OpMemberDecorate = 72;
        private const ushort OpCompositeExtract = 81;
        private const uint StorageClassPhysicalStorageBuffer = 5349u;
        private const uint DecorationOffset = 35u;
        private const uint MemoryOperandAligned = 2u;

        internal static List<string> Prepare(string forkRoot, string runtimeFolder)
        {
            var rows = new List<string>();
            string spvDir = Path.Combine(forkRoot, "spv");
            if (!Directory.Exists(spvDir))
                return rows;

            string[] spvFiles = Directory.GetFiles(spvDir, "*.spv", SearchOption.TopDirectoryOnly)
                .OrderBy(f => f, StringComparer.OrdinalIgnoreCase)
                .ToArray();
            if (spvFiles.Length == 0)
                return rows;

            string stamp = ComputeStamp(spvFiles);
            string safeRoot = Path.Combine(runtimeFolder, "spv-safe", stamp);
            string doneFile = Path.Combine(safeRoot, ".done");

            if (!File.Exists(doneFile))
            {
                string parent = Path.Combine(runtimeFolder, "spv-safe");
                if (Directory.Exists(parent))
                {
                    foreach (string old in Directory.GetDirectories(parent))
                    {
                        if (!string.Equals(Path.GetFileName(old), stamp, StringComparison.OrdinalIgnoreCase))
                        {
                            try { Directory.Delete(old, true); } catch { }
                        }
                    }
                }
                Directory.CreateDirectory(safeRoot);
                foreach (string src in spvFiles)
                {
                    try
                    {
                        byte[] original = File.ReadAllBytes(src);
                        byte[] rewritten;
                        if (TryScalarizePhysicalStorageLoads(original, out rewritten))
                        {
                            string dst = Path.Combine(safeRoot, Path.GetFileName(src));
                            File.WriteAllBytes(dst, rewritten);
                        }
                    }
                    catch { }
                }
                try { File.WriteAllText(doneFile, "ok\r\n", new UTF8Encoding(false)); } catch { }
            }

            if (Directory.Exists(safeRoot))
            {
                string rootPrefix = forkRoot.TrimEnd('\\', '/') + "\\";
                foreach (string dst in Directory.GetFiles(safeRoot, "*.spv"))
                {
                    if (!dst.StartsWith(rootPrefix, StringComparison.OrdinalIgnoreCase))
                        continue;
                    string rel = dst.Substring(rootPrefix.Length).Replace('\\', '/');
                    string key = "spv/" + Path.GetFileName(dst);
                    rows.Add("asset\t" + key + "\t" + rel);
                }
            }
            return rows;
        }

        private static string ComputeStamp(string[] files)
        {
            var sb = new StringBuilder("safevk-v1\n");
            foreach (string f in files)
            {
                var fi = new FileInfo(f);
                sb.Append(Path.GetFileName(f)).Append(':').Append(fi.Length).Append(':').Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
            }
            using (var sha = SHA256.Create())
            {
                byte[] hash = sha.ComputeHash(Encoding.UTF8.GetBytes(sb.ToString()));
                return BitConverter.ToString(hash).Replace("-", "").ToLowerInvariant().Substring(0, 12);
            }
        }

        internal static bool TryScalarizePhysicalStorageLoads(byte[] bytes, out byte[] output)
        {
            output = null;
            if (bytes == null || bytes.Length < 20 || (bytes.Length & 3) != 0)
                return false;

            int wordCount = bytes.Length / 4;
            var words = new uint[wordCount];
            Buffer.BlockCopy(bytes, 0, words, 0, bytes.Length);
            if (words[0] != SpvMagic)
                return false;

            bool anyChanged = false;
            for (int pass = 0; pass < 4; pass++)
            {
                uint[] next;
                if (!RunScalarizePass(words, out next))
                    break;
                words = next;
                anyChanged = true;
            }
            if (!anyChanged)
                return false;

            output = new byte[words.Length * 4];
            Buffer.BlockCopy(words, 0, output, 0, output.Length);
            return true;
        }

        private sealed class Inst
        {
            internal ushort Op;
            internal uint[] Words; // full instruction words including header word[0]
        }

        private sealed class LoadInfo
        {
            internal uint StructType;
            internal uint ResultId;
            internal uint PtrId;
            internal uint MemMask;
            internal uint Align;
            internal uint[] ExtraMemWords;
        }

        private static bool RunScalarizePass(uint[] words, out uint[] outWords)
        {
            outWords = null;
            uint bound = words[3];
            var insts = new List<Inst>(words.Length / 3);
            int idx = 5;
            while (idx < words.Length)
            {
                int wc = (int)(words[idx] >> 16);
                ushort op = (ushort)(words[idx] & 0xFFFF);
                if (wc <= 0 || idx + wc > words.Length)
                    return false;
                var w = new uint[wc];
                Array.Copy(words, idx, w, 0, wc);
                insts.Add(new Inst { Op = op, Words = w });
                idx += wc;
            }

            uint u32TypeId = 0;
            var structs = new Dictionary<uint, uint[]>();
            var psbPtrTypes = new Dictionary<uint, uint>(); // pointeeType -> ptrTypeId
            var ptrStorageClass = new Dictionary<uint, uint>(); // ptrTypeId -> storageClass
            var u32Constants = new Dictionary<uint, uint>(); // value -> constId
            var memberOffsets = new Dictionary<ulong, uint>(); // (structId<<32)|member -> byteOffset
            var valueTypes = new Dictionary<uint, uint>(); // resultId -> resultType

            foreach (var ins in insts)
            {
                var w = ins.Words;
                if (ins.Op == OpTypeInt && w.Length == 4 && w[2] == 32 && w[3] == 0)
                {
                    if (u32TypeId == 0) u32TypeId = w[1];
                }
                else if (ins.Op == OpTypeStruct && w.Length >= 2)
                {
                    var members = new uint[w.Length - 2];
                    for (int m = 0; m < members.Length; m++) members[m] = w[2 + m];
                    structs[w[1]] = members;
                }
                else if (ins.Op == OpTypePointer && w.Length == 4)
                {
                    ptrStorageClass[w[1]] = w[2];
                    if (w[2] == StorageClassPhysicalStorageBuffer && !psbPtrTypes.ContainsKey(w[3]))
                        psbPtrTypes[w[3]] = w[1];
                }
                else if (ins.Op == OpMemberDecorate && w.Length >= 5 && w[3] == DecorationOffset)
                {
                    ulong key = ((ulong)w[1] << 32) | w[2];
                    memberOffsets[key] = w[4];
                }
            }

            foreach (var ins in insts)
            {
                var w = ins.Words;
                if (ins.Op == OpConstant && w.Length == 4 && w[1] == u32TypeId)
                {
                    if (!u32Constants.ContainsKey(w[3]))
                        u32Constants[w[3]] = w[2];
                }
                if (HasResultAndType(ins.Op) && w.Length >= 3)
                    valueTypes[w[2]] = w[1];
            }

            // Find candidate PhysicalStorageBuffer struct OpLoad instructions
            var candidates = new Dictionary<uint, LoadInfo>();
            foreach (var ins in insts)
            {
                if (ins.Op != OpLoad || ins.Words.Length < 4) continue;
                uint resType = ins.Words[1];
                uint resId = ins.Words[2];
                uint ptrId = ins.Words[3];
                if (!structs.ContainsKey(resType)) continue;
                uint ptrType;
                uint sc;
                if (!valueTypes.TryGetValue(ptrId, out ptrType) ||
                    !ptrStorageClass.TryGetValue(ptrType, out sc) ||
                    sc != StorageClassPhysicalStorageBuffer)
                    continue;

                uint memMask = ins.Words.Length >= 5 ? ins.Words[4] : 0u;
                uint align = 0u;
                var extra = new List<uint>();
                if (ins.Words.Length >= 5)
                {
                    int mi = 5;
                    if ((memMask & MemoryOperandAligned) != 0 && mi < ins.Words.Length)
                        align = ins.Words[mi++];
                    while (mi < ins.Words.Length)
                        extra.Add(ins.Words[mi++]);
                }
                candidates[resId] = new LoadInfo {
                    StructType = resType,
                    ResultId = resId,
                    PtrId = ptrId,
                    MemMask = memMask,
                    Align = align,
                    ExtraMemWords = extra.ToArray()
                };
            }
            if (candidates.Count == 0)
                return false;

            // Verify every candidate is ONLY used by single-index OpCompositeExtract (plus optional OpName/OpDecorate)
            var badCandidates = new HashSet<uint>();
            foreach (var ins in insts)
            {
                if (ins.Op == OpName || ins.Op == OpMemberName || ins.Op == OpDecorate || ins.Op == OpMemberDecorate)
                    continue;
                var w = ins.Words;
                if (ins.Op == OpCompositeExtract && w.Length >= 5)
                {
                    uint comp = w[3];
                    if (candidates.ContainsKey(comp) && w.Length != 5)
                        badCandidates.Add(comp);
                    continue;
                }
                int opStart = FirstOperandIndex(ins.Op);
                for (int k = opStart; k < w.Length; k++)
                {
                    if (candidates.ContainsKey(w[k]))
                        badCandidates.Add(w[k]);
                }
            }
            foreach (uint bad in badCandidates)
                candidates.Remove(bad);
            if (candidates.Count == 0)
                return false;

            // Collect needed new types & constants
            var newTypeInsts = new List<Inst>();
            Func<uint> ensureU32Type = () =>
            {
                if (u32TypeId == 0)
                {
                    u32TypeId = bound++;
                    newTypeInsts.Add(MakeInst(OpTypeInt, u32TypeId, 32u, 0u));
                }
                return u32TypeId;
            };
            Func<uint, uint> ensureU32Const = val =>
            {
                uint cid;
                if (!u32Constants.TryGetValue(val, out cid))
                {
                    uint t = ensureU32Type();
                    cid = bound++;
                    u32Constants[val] = cid;
                    newTypeInsts.Add(MakeInst(OpConstant, t, cid, val));
                }
                return cid;
            };
            Func<uint, uint> ensurePsbPtrType = pointee =>
            {
                uint pid;
                if (!psbPtrTypes.TryGetValue(pointee, out pid))
                {
                    pid = bound++;
                    psbPtrTypes[pointee] = pid;
                    newTypeInsts.Add(MakeInst(OpTypePointer, pid, StorageClassPhysicalStorageBuffer, pointee));
                }
                return pid;
            };

            // Rewrite instructions
            var rewritten = new List<Inst>(insts.Count + candidates.Count * 2);
            int firstFuncPos = -1;
            foreach (var ins in insts)
            {
                var w = ins.Words;
                // Drop OpName / OpDecorate targeting removed OpLoad IDs
                if ((ins.Op == OpName || ins.Op == OpDecorate) && w.Length >= 2 && candidates.ContainsKey(w[1]))
                    continue;
                // Drop the aggregate OpLoad itself
                if (ins.Op == OpLoad && w.Length >= 3 && candidates.ContainsKey(w[2]))
                    continue;

                if (ins.Op == OpFunction && firstFuncPos < 0)
                    firstFuncPos = rewritten.Count;

                // Replace OpCompositeExtract %memberType %resId %loadId memberIdx
                if (ins.Op == OpCompositeExtract && w.Length == 5 && candidates.ContainsKey(w[3]))
                {
                    var load = candidates[w[3]];
                    uint memberType = w[1];
                    uint resId = w[2];
                    uint memberIdx = w[4];

                    uint ptrType = ensurePsbPtrType(memberType);
                    uint idxConst = ensureU32Const(memberIdx);
                    uint memberPtr = bound++;

                    rewritten.Add(MakeInst(OpAccessChain, ptrType, memberPtr, load.PtrId, idxConst));

                    uint offset = 0u;
                    memberOffsets.TryGetValue(((ulong)load.StructType << 32) | memberIdx, out offset);
                    uint newAlign = ComputeAlignment(load.Align, offset);
                    uint memMask = load.MemMask | MemoryOperandAligned;

                    var loadArgs = new List<uint>(5 + load.ExtraMemWords.Length) {
                        memberType, resId, memberPtr, memMask, newAlign
                    };
                    for (int e = 0; e < load.ExtraMemWords.Length; e++)
                        loadArgs.Add(load.ExtraMemWords[e]);
                    rewritten.Add(MakeInst(OpLoad, loadArgs.ToArray()));
                    continue;
                }

                rewritten.Add(ins);
            }

            // Insert any newly synthesized OpTypeInt / OpConstant / OpTypePointer right before the first OpFunction
            if (newTypeInsts.Count > 0)
            {
                int insertAt = firstFuncPos >= 0 ? firstFuncPos : rewritten.Count;
                rewritten.InsertRange(insertAt, newTypeInsts);
            }

            int totalWords = 5;
            foreach (var ins in rewritten) totalWords += ins.Words.Length;
            outWords = new uint[totalWords];
            outWords[0] = words[0];
            outWords[1] = words[1];
            outWords[2] = words[2];
            outWords[3] = bound;
            outWords[4] = words[4];
            int pos = 5;
            foreach (var ins in rewritten)
            {
                Array.Copy(ins.Words, 0, outWords, pos, ins.Words.Length);
                pos += ins.Words.Length;
            }
            return true;
        }

        private static uint ComputeAlignment(uint origAlign, uint offset)
        {
            uint a = origAlign == 0u ? 4u : origAlign;
            if (offset == 0u) return a;
            uint b = offset;
            while (b != 0u)
            {
                uint t = a % b;
                a = b;
                b = t;
            }
            return a == 0u ? 1u : a;
        }

        private static Inst MakeInst(ushort op, params uint[] args)
        {
            var w = new uint[1 + args.Length];
            w[0] = ((uint)w.Length << 16) | op;
            Array.Copy(args, 0, w, 1, args.Length);
            return new Inst { Op = op, Words = w };
        }

        private static bool HasResultAndType(ushort op)
        {
            switch (op)
            {
                case 41: case 42: case 43: case 44: case 45: case 46: case 48: case 49: case 50: case 51:
                case 54: case 55: case 57: case 59: case 61: case 65: case 66: case 67: case 68: case 70:
                case 77: case 78: case 79: case 80: case 81: case 82: case 83: case 84: case 109: case 110:
                case 111: case 112: case 113: case 114: case 115: case 116: case 117: case 118: case 119:
                case 120: case 121: case 122: case 123: case 124: case 125: case 126: case 127: case 128:
                case 129: case 130: case 131: case 132: case 133: case 134: case 135: case 136: case 137:
                case 138: case 139: case 140: case 141: case 142: case 143: case 144: case 145: case 146:
                case 169: case 245:
                    return true;
                default:
                    return false;
            }
        }

        private static int FirstOperandIndex(ushort op)
        {
            if (HasResultAndType(op)) return 3;
            switch (op)
            {
                case 62: // OpStore
                case 249: // OpBranch
                case 250: // OpBranchConditional
                case 251: // OpSwitch
                case 254: // OpReturnValue
                    return 1;
                default:
                    return 2;
            }
        }
    }
}
