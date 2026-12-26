using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    /// <summary>
    /// Chunk-level merger for overlapping Project Zomboid map cells (B42 LOTH/LOTP v1 and B41 v0).
    /// When two or more map mods ship the same (cellX, cellY), diffs each mod's 8x8 (or 10x10)
    /// chunks against the vanilla base cell so disjoint edits within the same cell coexist cleanly
    /// while preserving unaffected vanilla terrain and whole building footprints.
    /// </summary>
    internal static class CellMerger
    {
        internal enum BaseWorldMode
        {
            Auto = 0,
            OverlayVanilla = 1,
            Standalone = 2
        }

        internal static string BaseWorldFilePath()
        {
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "PZRE-Workshop-Bridge");
            return Path.Combine(dir, "map-base-world.txt");
        }

        internal static BaseWorldMode LoadBaseWorldMode()
        {
            try
            {
                string path = BaseWorldFilePath();
                if (!File.Exists(path)) return BaseWorldMode.Auto;
                string txt = File.ReadAllText(path, Encoding.UTF8).Trim();
                if (txt.Equals("OverlayVanilla", StringComparison.OrdinalIgnoreCase)) return BaseWorldMode.OverlayVanilla;
                if (txt.Equals("Standalone", StringComparison.OrdinalIgnoreCase)) return BaseWorldMode.Standalone;
            }
            catch { }
            return BaseWorldMode.Auto;
        }

        internal static void SaveBaseWorldMode(BaseWorldMode mode)
        {
            try
            {
                string path = BaseWorldFilePath();
                Directory.CreateDirectory(Path.GetDirectoryName(path));
                File.WriteAllText(path, mode.ToString(), new UTF8Encoding(false));
            }
            catch { }
        }

        internal enum OverlapMode
        {
            AutoMerge = 0,
            PreferOnConflict = 1,
            ForceWholeCell = 2
        }

        internal sealed class MapOverlapPolicy
        {
            internal OverlapMode Mode = OverlapMode.AutoMerge;
            internal string PreferredMod = "";
        }

        internal sealed class CellPreviewResult
        {
            internal Bitmap TerrainBitmap;
            internal int ChunkW;
            internal int ChunkH;
            internal int ChunksPerSide;
            internal int[] ChunkOwner;
            internal bool[] ChunkConflict;
            internal string[] SourceNames;
            internal MergeStats Stats;
        }

        internal static string PolicyFilePath()
        {
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "PZRE-Workshop-Bridge");
            return Path.Combine(dir, "map-overlaps.json");
        }

        internal static Dictionary<string, MapOverlapPolicy> LoadPolicies()
        {
            var map = new Dictionary<string, MapOverlapPolicy>(StringComparer.OrdinalIgnoreCase);
            try
            {
                string path = PolicyFilePath();
                if (!File.Exists(path)) return map;
                string txt = File.ReadAllText(path, Encoding.UTF8);
                var rx = new Regex(@"""([^""]+)""\s*:\s*\{\s*""mode""\s*:\s*""([^""]+)""\s*,\s*""mod""\s*:\s*""([^""]*)""\s*\}", RegexOptions.Compiled);
                foreach (Match m in rx.Matches(txt))
                {
                    OverlapMode mode = OverlapMode.AutoMerge;
                    string ms = m.Groups[2].Value;
                    if (ms.Equals("PreferOnConflict", StringComparison.OrdinalIgnoreCase)) mode = OverlapMode.PreferOnConflict;
                    else if (ms.Equals("ForceWholeCell", StringComparison.OrdinalIgnoreCase)) mode = OverlapMode.ForceWholeCell;
                    map[m.Groups[1].Value] = new MapOverlapPolicy { Mode = mode, PreferredMod = m.Groups[3].Value };
                }
            }
            catch { }
            return map;
        }

        internal static void SavePolicies(Dictionary<string, MapOverlapPolicy> policies)
        {
            try
            {
                string path = PolicyFilePath();
                Directory.CreateDirectory(Path.GetDirectoryName(path));
                var sb = new StringBuilder();
                sb.AppendLine("{");
                var items = policies.Where(kv => kv.Value != null && kv.Value.Mode != OverlapMode.AutoMerge).OrderBy(kv => kv.Key, StringComparer.OrdinalIgnoreCase).ToList();
                for (int i = 0; i < items.Count; i++)
                {
                    var kv = items[i];
                    string key = kv.Key.Replace("\\", "\\\\").Replace("\"", "\\\"");
                    string mod = (kv.Value.PreferredMod ?? "").Replace("\\", "\\\\").Replace("\"", "\\\"");
                    sb.Append("  \"").Append(key).Append("\": { \"mode\": \"").Append(kv.Value.Mode.ToString())
                      .Append("\", \"mod\": \"").Append(mod).Append("\" }");
                    if (i + 1 < items.Count) sb.Append(',');
                    sb.AppendLine();
                }
                sb.AppendLine("}");
                File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
            }
            catch { }
        }

        internal sealed class CellLayerInput
        {
            internal string ModId;
            internal string HeaderPath;
            internal string PackPath;
        }

        internal sealed class MergeStats
        {
            internal int TotalChunks;
            internal int VanillaChunks;
            internal int MergedModChunks;
            internal int ConflictChunks;
            internal Dictionary<string, int> ChunksByMod = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        }

        private sealed class RoomRect
        {
            internal int X, Y, W, H;
        }

        private sealed class RoomMeta
        {
            internal int Type, X, Y;
        }

        private sealed class RoomDef
        {
            internal string Name;
            internal int Level;
            internal List<RoomRect> Rects = new List<RoomRect>();
            internal List<RoomMeta> Meta = new List<RoomMeta>();
        }

        private sealed class SquareData
        {
            internal int RoomId = -1;
            internal int[] Tiles;
        }

        private sealed class ChunkData
        {
            // Indexed by (z - MinZ) * ChunkW * ChunkH + x * ChunkH + y
            internal SquareData[] Squares;
            internal bool HasAnyTile;
            internal bool HasStructuralTile;
            internal ulong CanonicalHash;
        }

        private sealed class ParsedCell
        {
            internal string SourceId;
            internal int Version;
            internal int ChunkW;
            internal int ChunkH;
            internal int ChunksPerSide;
            internal int MinZ;
            internal int MaxZ;
            internal List<string> Tiles = new List<string>();
            internal List<RoomDef> Rooms = new List<RoomDef>();
            internal List<int[]> Buildings = new List<int[]>();
            internal byte[] ZombieIntensity;
            internal ChunkData[] Chunks;

            internal int Levels { get { return MaxZ - MinZ + 1; } }
        }

        internal static bool MergeCell(string vanillaHeaderPath, string vanillaPackPath,
            List<CellLayerInput> modLayers, string outHeaderPath, string outPackPath, out MergeStats stats,
            MapOverlapPolicy policy = null)
        {
            stats = null;
            if (modLayers == null || modLayers.Count < 2)
                return false;

            try
            {
                ParsedCell vanilla = null;
                if (!string.IsNullOrEmpty(vanillaHeaderPath) && !string.IsNullOrEmpty(vanillaPackPath) &&
                    File.Exists(vanillaHeaderPath) && File.Exists(vanillaPackPath))
                {
                    vanilla = ParseCell("vanilla", vanillaHeaderPath, vanillaPackPath);
                }

                var parsedMods = new List<ParsedCell>();
                foreach (var layer in modLayers)
                {
                    if (string.IsNullOrEmpty(layer.HeaderPath) || string.IsNullOrEmpty(layer.PackPath) ||
                        !File.Exists(layer.HeaderPath) || !File.Exists(layer.PackPath))
                        return false;
                    var parsed = ParseCell(layer.ModId ?? "mod", layer.HeaderPath, layer.PackPath);
                    if (parsed == null)
                        return false;
                    parsedMods.Add(parsed);
                }

                // All layers must share the same chunk grid (e.g. B42 8x8 / 32x32 or B41 10x10 / 30x30).
                int chunkW = parsedMods[0].ChunkW;
                int chunkH = parsedMods[0].ChunkH;
                int chunksPerSide = parsedMods[0].ChunksPerSide;
                int outVersion = parsedMods[0].Version;
                foreach (var m in parsedMods)
                {
                    if (m.ChunkW != chunkW || m.ChunkH != chunkH || m.ChunksPerSide != chunksPerSide)
                        return false;
                    if (m.Version > outVersion)
                        outVersion = m.Version;
                }
                if (vanilla != null && (vanilla.ChunkW != chunkW || vanilla.ChunkH != chunkH || vanilla.ChunksPerSide != chunksPerSide))
                    vanilla = null;

                int numChunks = chunksPerSide * chunksPerSide;
                var allSources = new ParsedCell[parsedMods.Count + 1];
                allSources[0] = vanilla;
                for (int i = 0; i < parsedMods.Count; i++)
                    allSources[i + 1] = parsedMods[i];

                bool[] conflicts;
                int[] owner = ResolveChunkOwnership(vanilla, parsedMods, allSources, chunkW, chunkH, chunksPerSide, policy, out stats, out conflicts);

                // Determine unified Z range across all winning sources.
                int mergedMinZ = int.MaxValue;
                int mergedMaxZ = int.MinValue;
                var usedSources = new HashSet<int>(owner);
                foreach (int sIdx in usedSources)
                {
                    var src = allSources[sIdx];
                    if (src == null) continue;
                    if (src.MinZ < mergedMinZ) mergedMinZ = src.MinZ;
                    if (src.MaxZ > mergedMaxZ) mergedMaxZ = src.MaxZ;
                }
                if (mergedMinZ > mergedMaxZ)
                {
                    mergedMinZ = 0;
                    mergedMaxZ = 7;
                }
                if (outVersion == 0 && mergedMinZ < 0)
                    outVersion = 1;

                // Build unified tile table, rooms, buildings, and zombie intensity.
                var mergedTiles = new List<string>();
                var tileLookup = new Dictionary<string, int>(StringComparer.Ordinal);
                var tileRemap = new int[allSources.Length][];
                for (int sIdx = 0; sIdx < allSources.Length; sIdx++)
                {
                    if (!usedSources.Contains(sIdx) || allSources[sIdx] == null) continue;
                    var src = allSources[sIdx];
                    var map = new int[src.Tiles.Count];
                    for (int t = 0; t < src.Tiles.Count; t++)
                    {
                        string name = src.Tiles[t];
                        int id;
                        if (!tileLookup.TryGetValue(name, out id))
                        {
                            id = mergedTiles.Count;
                            mergedTiles.Add(name);
                            tileLookup[name] = id;
                        }
                        map[t] = id;
                    }
                    tileRemap[sIdx] = map;
                }

                // Collect rooms referenced by each winning source's chunks and rebuild buildings.
                var mergedRooms = new List<RoomDef>();
                var mergedBuildings = new List<int[]>();
                var roomRemap = new Dictionary<int, int>[allSources.Length];
                for (int sIdx = 0; sIdx < allSources.Length; sIdx++)
                {
                    if (!usedSources.Contains(sIdx) || allSources[sIdx] == null) continue;
                    var src = allSources[sIdx];
                    var usedRoomIds = new HashSet<int>();
                    for (int c = 0; c < numChunks; c++)
                    {
                        if (owner[c] != sIdx) continue;
                        var ch = src.Chunks[c];
                        for (int i = 0; i < ch.Squares.Length; i++)
                        {
                            var sq = ch.Squares[i];
                            if (sq != null && sq.RoomId >= 0 && sq.RoomId < src.Rooms.Count)
                                usedRoomIds.Add(sq.RoomId);
                        }
                    }

                    // Also include all sibling rooms of any kept building so building defs stay complete.
                    foreach (var bldg in src.Buildings)
                    {
                        bool keepBldg = false;
                        foreach (int rId in bldg)
                            if (usedRoomIds.Contains(rId)) { keepBldg = true; break; }
                        if (!keepBldg) continue;
                        foreach (int rId in bldg)
                            if (rId >= 0 && rId < src.Rooms.Count) usedRoomIds.Add(rId);
                    }

                    var rMap = new Dictionary<int, int>();
                    foreach (int oldId in usedRoomIds.OrderBy(x => x))
                    {
                        rMap[oldId] = mergedRooms.Count;
                        mergedRooms.Add(src.Rooms[oldId]);
                    }
                    roomRemap[sIdx] = rMap;

                    foreach (var bldg in src.Buildings)
                    {
                        var newBldg = new List<int>();
                        foreach (int oldId in bldg)
                        {
                            int newId;
                            if (rMap.TryGetValue(oldId, out newId))
                                newBldg.Add(newId);
                        }
                        if (newBldg.Count > 0)
                            mergedBuildings.Add(newBldg.ToArray());
                    }
                }

                // Merge zombie intensity grid per chunk.
                var mergedZombie = new byte[numChunks];
                for (int c = 0; c < numChunks; c++)
                {
                    var src = allSources[owner[c]];
                    if (src != null && src.ZombieIntensity != null && c < src.ZombieIntensity.Length)
                        mergedZombie[c] = src.ZombieIntensity[c];
                }

                // Write merged LOTH (.lotheader) and LOTP (.lotpack).
                WriteLotHeader(outHeaderPath, outVersion, mergedTiles, chunkW, chunkH, mergedMinZ, mergedMaxZ,
                    mergedRooms, mergedBuildings, mergedZombie);
                WriteLotPack(outPackPath, outVersion, chunksPerSide, chunkW, chunkH, mergedMinZ, mergedMaxZ,
                    allSources, owner, tileRemap, roomRemap);

                return true;
            }
            catch
            {
                return false;
            }
        }

        private static ParsedCell ParseCell(string sourceId, string headerPath, string packPath)
        {
            var cell = new ParsedCell { SourceId = sourceId };
            byte[] hBytes = File.ReadAllBytes(headerPath);
            int pos = 0;

            if (hBytes.Length < 12) return null;
            if (hBytes[0] == 'L' && hBytes[1] == 'O' && hBytes[2] == 'T' && hBytes[3] == 'H')
            {
                pos = 4;
                cell.Version = BitConverter.ToInt32(hBytes, pos); pos += 4;
            }
            else
            {
                cell.Version = BitConverter.ToInt32(hBytes, pos); pos += 4;
            }

            int tileCount = BitConverter.ToInt32(hBytes, pos); pos += 4;
            if (tileCount < 0 || tileCount > 500000) return null;
            cell.Tiles.Capacity = tileCount;
            for (int i = 0; i < tileCount; i++)
                cell.Tiles.Add(ReadLine(hBytes, ref pos));

            if (cell.Version == 0)
            {
                pos += 1; // B41 unused byte
                cell.ChunkW = BitConverter.ToInt32(hBytes, pos); pos += 4;
                cell.ChunkH = BitConverter.ToInt32(hBytes, pos); pos += 4;
                int levels = BitConverter.ToInt32(hBytes, pos); pos += 4;
                cell.MinZ = 0;
                cell.MaxZ = Math.Max(0, levels - 1);
            }
            else
            {
                cell.ChunkW = BitConverter.ToInt32(hBytes, pos); pos += 4;
                cell.ChunkH = BitConverter.ToInt32(hBytes, pos); pos += 4;
                cell.MinZ = BitConverter.ToInt32(hBytes, pos); pos += 4;
                cell.MaxZ = BitConverter.ToInt32(hBytes, pos); pos += 4;
            }

            if (cell.ChunkW <= 0 || cell.ChunkH <= 0 || cell.MaxZ < cell.MinZ) return null;

            int roomCount = BitConverter.ToInt32(hBytes, pos); pos += 4;
            if (roomCount < 0 || roomCount > 200000) return null;
            for (int r = 0; r < roomCount; r++)
            {
                var room = new RoomDef { Name = ReadLine(hBytes, ref pos) };
                room.Level = BitConverter.ToInt32(hBytes, pos); pos += 4;
                int rectCount = BitConverter.ToInt32(hBytes, pos); pos += 4;
                for (int ri = 0; ri < rectCount; ri++)
                {
                    room.Rects.Add(new RoomRect
                    {
                        X = BitConverter.ToInt32(hBytes, pos),
                        Y = BitConverter.ToInt32(hBytes, pos + 4),
                        W = BitConverter.ToInt32(hBytes, pos + 8),
                        H = BitConverter.ToInt32(hBytes, pos + 12)
                    });
                    pos += 16;
                }
                int metaCount = BitConverter.ToInt32(hBytes, pos); pos += 4;
                for (int mi = 0; mi < metaCount; mi++)
                {
                    room.Meta.Add(new RoomMeta
                    {
                        Type = BitConverter.ToInt32(hBytes, pos),
                        X = BitConverter.ToInt32(hBytes, pos + 4),
                        Y = BitConverter.ToInt32(hBytes, pos + 8)
                    });
                    pos += 12;
                }
                cell.Rooms.Add(room);
            }

            int bldgCount = BitConverter.ToInt32(hBytes, pos); pos += 4;
            if (bldgCount < 0 || bldgCount > 200000) return null;
            for (int b = 0; b < bldgCount; b++)
            {
                int rc = BitConverter.ToInt32(hBytes, pos); pos += 4;
                var arr = new int[rc];
                for (int k = 0; k < rc; k++)
                {
                    arr[k] = BitConverter.ToInt32(hBytes, pos);
                    pos += 4;
                }
                cell.Buildings.Add(arr);
            }

            int remaining = hBytes.Length - pos;
            cell.ChunksPerSide = cell.ChunkW == 8 ? 32 : 30;
            int expectedChunks = cell.ChunksPerSide * cell.ChunksPerSide;
            cell.ZombieIntensity = new byte[expectedChunks];
            if (remaining >= expectedChunks)
                Buffer.BlockCopy(hBytes, pos, cell.ZombieIntensity, 0, expectedChunks);

            // Parse LOTP (.lotpack)
            byte[] pBytes = File.ReadAllBytes(packPath);
            int pPos = 0;
            if (pBytes.Length < 12) return null;
            if (pBytes[0] == 'L' && pBytes[1] == 'O' && pBytes[2] == 'T' && pBytes[3] == 'P')
            {
                pPos = 4;
                pPos += 4; // pack version
            }
            int numChunks = BitConverter.ToInt32(pBytes, pPos); pPos += 4;
            if (numChunks != expectedChunks) return null;

            var offsets = new long[numChunks];
            for (int i = 0; i < numChunks; i++)
            {
                offsets[i] = BitConverter.ToInt64(pBytes, pPos);
                pPos += 8;
            }

            int zLevels = cell.Levels;
            int squaresPerChunk = zLevels * cell.ChunkW * cell.ChunkH;
            cell.Chunks = new ChunkData[numChunks];

            for (int c = 0; c < numChunks; c++)
            {
                var ch = new ChunkData { Squares = new SquareData[squaresPerChunk] };
                long cPos = offsets[c];
                long cEnd = (c + 1 < numChunks) ? offsets[c + 1] : pBytes.Length;
                int skip = 0;
                ulong hash = 14695981039346656037UL; // FNV-1a 64-bit
                int sqIdx = 0;

                for (int z = cell.MinZ; z <= cell.MaxZ; z++)
                {
                    for (int x = 0; x < cell.ChunkW; x++)
                    {
                        for (int y = 0; y < cell.ChunkH; y++, sqIdx++)
                        {
                            if (skip > 0)
                            {
                                skip--;
                                continue;
                            }
                            if (cPos + 4 > cEnd) break;
                            int cnt = BitConverter.ToInt32(pBytes, (int)cPos); cPos += 4;
                            if (cnt == -1)
                            {
                                if (cPos + 4 > cEnd) break;
                                skip = BitConverter.ToInt32(pBytes, (int)cPos); cPos += 4;
                                skip--;
                                continue;
                            }
                            if (cnt > 1)
                            {
                                if (cPos + 4 * cnt > cEnd) break;
                                int roomId = BitConverter.ToInt32(pBytes, (int)cPos); cPos += 4;
                                int nTiles = cnt - 1;
                                var tiles = new int[nTiles];
                                for (int t = 0; t < nTiles; t++)
                                {
                                    int tid = BitConverter.ToInt32(pBytes, (int)cPos); cPos += 4;
                                    tiles[t] = tid;
                                }
                                ch.Squares[sqIdx] = new SquareData { RoomId = roomId, Tiles = tiles };
                                if (nTiles > 0) ch.HasAnyTile = true;
                                if (roomId >= 0) ch.HasStructuralTile = true;

                                // Hash canonical (z, x, y, tile names) so different tile string tables compare equal!
                                hash ^= (ulong)(uint)(z + 1024); hash *= 1099511628211UL;
                                hash ^= (ulong)(uint)x; hash *= 1099511628211UL;
                                hash ^= (ulong)(uint)y; hash *= 1099511628211UL;
                                for (int t = 0; t < nTiles; t++)
                                {
                                    int tid = tiles[t];
                                    string tName = (tid >= 0 && tid < cell.Tiles.Count) ? cell.Tiles[tid] : "";
                                    if (!ch.HasStructuralTile && !IsNaturalTerrainTile(tName))
                                        ch.HasStructuralTile = true;
                                    for (int ci = 0; ci < tName.Length; ci++)
                                    {
                                        hash ^= tName[ci];
                                        hash *= 1099511628211UL;
                                    }
                                    hash ^= 0xFF; hash *= 1099511628211UL;
                                }
                            }
                        }
                    }
                }
                ch.CanonicalHash = hash;
                cell.Chunks[c] = ch;
            }
            return cell;
        }

        private static string ReadLine(byte[] data, ref int pos)
        {
            int start = pos;
            while (pos < data.Length && data[pos] != (byte)'\n')
                pos++;
            int len = pos - start;
            if (len > 0 && data[start + len - 1] == (byte)'\r')
                len--;
            if (pos < data.Length && data[pos] == (byte)'\n')
                pos++;
            return Encoding.UTF8.GetString(data, start, len);
        }

        private static void WriteLine(BinaryWriter bw, string value)
        {
            if (!string.IsNullOrEmpty(value))
            {
                byte[] b = Encoding.UTF8.GetBytes(value);
                bw.Write(b);
            }
            bw.Write((byte)'\n');
        }

        private static void WriteLotHeader(string path, int version, List<string> tiles, int chunkW, int chunkH,
            int minZ, int maxZ, List<RoomDef> rooms, List<int[]> buildings, byte[] zombieIntensity)
        {
            using (var fs = new FileStream(path, FileMode.Create, FileAccess.Write, FileShare.None))
            using (var bw = new BinaryWriter(fs, Encoding.UTF8, false))
            {
                if (version >= 1)
                {
                    bw.Write((byte)'L'); bw.Write((byte)'O'); bw.Write((byte)'T'); bw.Write((byte)'H');
                }
                bw.Write(version);
                bw.Write(tiles.Count);
                for (int i = 0; i < tiles.Count; i++)
                    WriteLine(bw, tiles[i]);

                if (version == 0)
                {
                    bw.Write((byte)0);
                    bw.Write(chunkW);
                    bw.Write(chunkH);
                    bw.Write(maxZ - minZ + 1);
                }
                else
                {
                    bw.Write(chunkW);
                    bw.Write(chunkH);
                    bw.Write(minZ);
                    bw.Write(maxZ);
                }

                bw.Write(rooms.Count);
                foreach (var r in rooms)
                {
                    WriteLine(bw, r.Name);
                    bw.Write(r.Level);
                    bw.Write(r.Rects.Count);
                    foreach (var rect in r.Rects)
                    {
                        bw.Write(rect.X); bw.Write(rect.Y); bw.Write(rect.W); bw.Write(rect.H);
                    }
                    bw.Write(r.Meta.Count);
                    foreach (var m in r.Meta)
                    {
                        bw.Write(m.Type); bw.Write(m.X); bw.Write(m.Y);
                    }
                }

                bw.Write(buildings.Count);
                foreach (var b in buildings)
                {
                    bw.Write(b.Length);
                    for (int i = 0; i < b.Length; i++)
                        bw.Write(b[i]);
                }

                bw.Write(zombieIntensity);
            }
        }

        private static void WriteLotPack(string path, int version, int chunksPerSide, int chunkW, int chunkH,
            int minZ, int maxZ, ParsedCell[] allSources, int[] owner, int[][] tileRemap, Dictionary<int, int>[] roomRemap)
        {
            int numChunks = chunksPerSide * chunksPerSide;
            var offsets = new long[numChunks];

            using (var fs = new FileStream(path, FileMode.Create, FileAccess.Write, FileShare.None))
            using (var bw = new BinaryWriter(fs, Encoding.UTF8, false))
            {
                if (version >= 1)
                {
                    bw.Write((byte)'L'); bw.Write((byte)'O'); bw.Write((byte)'T'); bw.Write((byte)'P');
                    bw.Write(version);
                }
                bw.Write(numChunks);
                long tablePos = fs.Position;
                for (int i = 0; i < numChunks; i++)
                    bw.Write(0L);

                for (int c = 0; c < numChunks; c++)
                {
                    offsets[c] = fs.Position;
                    int sIdx = owner[c];
                    var src = allSources[sIdx];
                    var ch = src.Chunks[c];
                    var tMap = tileRemap[sIdx];
                    var rMap = roomRemap[sIdx];
                    int skip = 0;

                    for (int z = minZ; z <= maxZ; z++)
                    {
                        bool inSrcZ = z >= src.MinZ && z <= src.MaxZ;
                        int zOff = inSrcZ ? (z - src.MinZ) * chunkW * chunkH : -1;
                        for (int x = 0; x < chunkW; x++)
                        {
                            for (int y = 0; y < chunkH; y++)
                            {
                                SquareData sq = inSrcZ ? ch.Squares[zOff + x * chunkH + y] : null;
                                if (sq == null || sq.Tiles == null || sq.Tiles.Length == 0)
                                {
                                    skip++;
                                    continue;
                                }
                                if (skip > 0)
                                {
                                    bw.Write(-1);
                                    bw.Write(skip);
                                    skip = 0;
                                }
                                int newRoom = -1;
                                if (sq.RoomId >= 0 && rMap != null)
                                    rMap.TryGetValue(sq.RoomId, out newRoom);
                                bw.Write(sq.Tiles.Length + 1);
                                bw.Write(newRoom);
                                for (int t = 0; t < sq.Tiles.Length; t++)
                                {
                                    int oldTid = sq.Tiles[t];
                                    int newTid = (oldTid >= 0 && oldTid < tMap.Length) ? tMap[oldTid] : 0;
                                    bw.Write(newTid);
                                }
                            }
                        }
                    }
                    if (skip > 0)
                    {
                        bw.Write(-1);
                        bw.Write(skip);
                    }
                }

                fs.Seek(tablePos, SeekOrigin.Begin);
                for (int i = 0; i < numChunks; i++)
                    bw.Write(offsets[i]);
            }
        }

        private static int[] ResolveChunkOwnership(ParsedCell vanilla, List<ParsedCell> parsedMods,
            ParsedCell[] allSources, int chunkW, int chunkH, int chunksPerSide, MapOverlapPolicy policy,
            out MergeStats stats, out bool[] conflictMask)
        {
            int numChunks = chunksPerSide * chunksPerSide;
            var modTouched = new bool[parsedMods.Count][];
            for (int m = 0; m < parsedMods.Count; m++)
            {
                var cell = parsedMods[m];
                var touched = new bool[numChunks];
                for (int c = 0; c < numChunks; c++)
                {
                    if (vanilla != null)
                        touched[c] = cell.Chunks[c].HasStructuralTile && cell.Chunks[c].CanonicalHash != vanilla.Chunks[c].CanonicalHash;
                    else
                        touched[c] = cell.Chunks[c].HasStructuralTile;
                }

                foreach (var bldg in cell.Buildings)
                {
                    var bldgChunks = new HashSet<int>();
                    bool anyTouched = false;
                    foreach (int rIdx in bldg)
                    {
                        if (rIdx < 0 || rIdx >= cell.Rooms.Count) continue;
                        foreach (var rect in cell.Rooms[rIdx].Rects)
                        {
                            int x0 = Math.Max(0, rect.X / chunkW);
                            int y0 = Math.Max(0, rect.Y / chunkH);
                            int x1 = Math.Min(chunksPerSide - 1, (rect.X + Math.Max(1, rect.W) - 1) / chunkW);
                            int y1 = Math.Min(chunksPerSide - 1, (rect.Y + Math.Max(1, rect.H) - 1) / chunkH);
                            for (int cx = x0; cx <= x1; cx++)
                                for (int cy = y0; cy <= y1; cy++)
                                {
                                    int ci = cx * chunksPerSide + cy;
                                    bldgChunks.Add(ci);
                                    if (touched[ci]) anyTouched = true;
                                }
                        }
                    }
                    if (anyTouched)
                    {
                        foreach (int ci in bldgChunks)
                            touched[ci] = true;
                    }
                }
                modTouched[m] = touched;
            }

            int preferredIdx = -1;
            if (policy != null && !string.IsNullOrEmpty(policy.PreferredMod))
            {
                for (int m = 0; m < parsedMods.Count; m++)
                {
                    if (parsedMods[m].SourceId.Equals(policy.PreferredMod, StringComparison.OrdinalIgnoreCase))
                    {
                        preferredIdx = m;
                        break;
                    }
                }
            }

            var owner = new int[numChunks];
            conflictMask = new bool[numChunks];
            stats = new MergeStats { TotalChunks = numChunks };

            if (policy != null && policy.Mode == OverlapMode.ForceWholeCell && preferredIdx >= 0)
            {
                int forcedSource = preferredIdx + 1;
                string forcedId = allSources[forcedSource].SourceId;
                for (int c = 0; c < numChunks; c++)
                {
                    owner[c] = forcedSource;
                    int touches = 0;
                    for (int m = 0; m < parsedMods.Count; m++)
                        if (modTouched[m][c]) touches++;
                    if (touches > 1)
                    {
                        conflictMask[c] = true;
                        stats.ConflictChunks++;
                    }
                }
                stats.MergedModChunks = numChunks;
                stats.ChunksByMod[forcedId] = numChunks;
                return owner;
            }

            for (int c = 0; c < numChunks; c++)
            {
                int win = vanilla != null ? 0 : parsedMods.Count;
                int touchCount = 0;
                for (int m = 0; m < parsedMods.Count; m++)
                {
                    if (modTouched[m][c])
                    {
                        win = m + 1;
                        touchCount++;
                    }
                }
                if (touchCount > 1)
                {
                    conflictMask[c] = true;
                    if (policy != null && policy.Mode == OverlapMode.PreferOnConflict &&
                        preferredIdx >= 0 && modTouched[preferredIdx][c])
                    {
                        win = preferredIdx + 1;
                    }
                }
                owner[c] = win;
                if (win == 0)
                {
                    stats.VanillaChunks++;
                }
                else
                {
                    stats.MergedModChunks++;
                    if (touchCount > 1)
                        stats.ConflictChunks++;
                    string id = allSources[win].SourceId;
                    int prev;
                    stats.ChunksByMod.TryGetValue(id, out prev);
                    stats.ChunksByMod[id] = prev + 1;
                }
            }
            return owner;
        }

        internal static CellPreviewResult AnalyzeAndPreviewCell(string vanillaHeaderPath, string vanillaPackPath,
            List<CellLayerInput> modLayers, MapOverlapPolicy policy = null)
        {
            if (modLayers == null || modLayers.Count == 0)
                return null;
            try
            {
                ParsedCell vanilla = null;
                if (!string.IsNullOrEmpty(vanillaHeaderPath) && !string.IsNullOrEmpty(vanillaPackPath) &&
                    File.Exists(vanillaHeaderPath) && File.Exists(vanillaPackPath))
                {
                    vanilla = ParseCell("Vanilla", vanillaHeaderPath, vanillaPackPath);
                }

                var parsedMods = new List<ParsedCell>();
                foreach (var layer in modLayers)
                {
                    if (string.IsNullOrEmpty(layer.HeaderPath) || string.IsNullOrEmpty(layer.PackPath) ||
                        !File.Exists(layer.HeaderPath) || !File.Exists(layer.PackPath))
                        continue;
                    var p = ParseCell(layer.ModId ?? "mod", layer.HeaderPath, layer.PackPath);
                    if (p != null) parsedMods.Add(p);
                }
                if (parsedMods.Count == 0) return null;

                int chunkW = parsedMods[0].ChunkW;
                int chunkH = parsedMods[0].ChunkH;
                int chunksPerSide = parsedMods[0].ChunksPerSide;
                parsedMods = parsedMods.Where(m => m.ChunkW == chunkW && m.ChunkH == chunkH && m.ChunksPerSide == chunksPerSide).ToList();
                if (parsedMods.Count == 0) return null;
                if (vanilla != null && (vanilla.ChunkW != chunkW || vanilla.ChunkH != chunkH || vanilla.ChunksPerSide != chunksPerSide))
                    vanilla = null;

                var allSources = new ParsedCell[parsedMods.Count + 1];
                allSources[0] = vanilla;
                var sourceNames = new string[parsedMods.Count + 1];
                sourceNames[0] = "Vanilla";
                for (int i = 0; i < parsedMods.Count; i++)
                {
                    allSources[i + 1] = parsedMods[i];
                    sourceNames[i + 1] = parsedMods[i].SourceId;
                }

                MergeStats stats;
                bool[] conflicts;
                int[] owner = ResolveChunkOwnership(vanilla, parsedMods, allSources, chunkW, chunkH, chunksPerSide, policy, out stats, out conflicts);

                int sidePx = chunksPerSide * chunkW;
                var bmp = new Bitmap(sidePx, sidePx, PixelFormat.Format32bppArgb);
                var data = bmp.LockBits(new Rectangle(0, 0, sidePx, sidePx), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                try
                {
                    var pixels = new int[sidePx * sidePx];
                    int bg = unchecked((int)0xFF14181E);
                    for (int i = 0; i < pixels.Length; i++) pixels[i] = bg;

                    // Pre-classify each source's tile table into ARGB colors for fast preview rendering.
                    var tileColors = new int[allSources.Length][];
                    for (int s = 0; s < allSources.Length; s++)
                    {
                        var src = allSources[s];
                        if (src == null) continue;
                        var arr = new int[src.Tiles.Count];
                        for (int t = 0; t < src.Tiles.Count; t++)
                            arr[t] = ClassifyTileColor(src.Tiles[t]);
                        tileColors[s] = arr;
                    }

                    for (int cx = 0; cx < chunksPerSide; cx++)
                    {
                        for (int cy = 0; cy < chunksPerSide; cy++)
                        {
                            int ci = cx * chunksPerSide + cy;
                            int sIdx = owner[ci];
                            var src = allSources[sIdx];
                            if (src == null) continue;
                            var ch = src.Chunks[ci];
                            var tCols = tileColors[sIdx];
                            int zStart = Math.Max(src.MinZ, 0);
                            for (int lx = 0; lx < chunkW; lx++)
                            {
                                int px = cx * chunkW + lx;
                                for (int ly = 0; ly < chunkH; ly++)
                                {
                                    int py = cy * chunkH + ly;
                                    int color = bg;
                                    for (int z = src.MaxZ; z >= zStart; z--)
                                    {
                                        var sq = ch.Squares[(z - src.MinZ) * chunkW * chunkH + lx * chunkH + ly];
                                        if (sq == null || sq.Tiles == null || sq.Tiles.Length == 0) continue;
                                        for (int ti = sq.Tiles.Length - 1; ti >= 0; ti--)
                                        {
                                            int tid = sq.Tiles[ti];
                                            if (tid >= 0 && tid < tCols.Length && tCols[tid] != 0)
                                            {
                                                color = tCols[tid];
                                                break;
                                            }
                                        }
                                        if (color != bg) break;
                                    }
                                    pixels[py * sidePx + px] = color;
                                }
                            }
                        }
                    }
                    Marshal.Copy(pixels, 0, data.Scan0, pixels.Length);
                }
                finally
                {
                    bmp.UnlockBits(data);
                }

                return new CellPreviewResult
                {
                    TerrainBitmap = bmp,
                    ChunkW = chunkW,
                    ChunkH = chunkH,
                    ChunksPerSide = chunksPerSide,
                    ChunkOwner = owner,
                    ChunkConflict = conflicts,
                    SourceNames = sourceNames,
                    Stats = stats
                };
            }
            catch
            {
                return null;
            }
        }

        private static bool IsNaturalTerrainTile(string tile)
        {
            if (string.IsNullOrEmpty(tile)) return true;
            string t = tile.ToLowerInvariant();
            if (t.StartsWith("blends_natural_01") || t.StartsWith("blends_grassoverlays")) return true;
            if (t.StartsWith("vegetation_trees") || t.StartsWith("vegetation_groundcover") || t.StartsWith("vegetation_foliage")) return true;
            if (t.StartsWith("e_") || t.StartsWith("d_generic_1_") || t.StartsWith("d_plants_") || t.StartsWith("d_floorleaves_")) return true;
            if (t.StartsWith("floors_exterior_natural") || t.StartsWith("boulders_") || t.StartsWith("crafting_foraging")) return true;
            return false;
        }

        private static int ClassifyTileColor(string tile)
        {
            if (string.IsNullOrEmpty(tile)) return 0;
            string t = tile.ToLowerInvariant();
            if (t.Contains("water") || t.Contains("river") || t.Contains("lake")) return unchecked((int)0xFF28557A);
            if (t.Contains("roof")) return unchecked((int)0xFF7B4E3E);
            if (t.Contains("walls_")) return unchecked((int)0xFFB8A99A);
            if (t.Contains("street") || t.Contains("asphalt") || t.Contains("road") || t.Contains("parking")) return unchecked((int)0xFF42464D);
            if (t.Contains("sidewalk") || t.Contains("concrete") || t.Contains("pavement") || t.Contains("gravel")) return unchecked((int)0xFF6B6F73);
            if (t.Contains("floors_interior") || t.Contains("floor")) return unchecked((int)0xFF8C7B65);
            if (t.Contains("tree") || t.Contains("bush") || t.Contains("hedge") || t.Contains("foliage")) return unchecked((int)0xFF234721);
            if (t.Contains("grass") || t.Contains("natural_01")) return unchecked((int)0xFF3E6334);
            if (t.Contains("dirt") || t.Contains("sand") || t.Contains("mud") || t.Contains("farm")) return unchecked((int)0xFF5E513A);
            if (t.Contains("fence") || t.Contains("rail")) return unchecked((int)0xFF8A8275);
            if (t.Contains("furniture") || t.Contains("appliance") || t.Contains("fixture")) return unchecked((int)0xFF9C8464);
            return unchecked((int)0xFF4F5C4A);
        }
    }
}
