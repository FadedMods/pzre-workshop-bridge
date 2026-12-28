using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    internal static class MapBake
    {
        [DllImport("Kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern bool CreateHardLink(string lpFileName, string lpExistingFileName, IntPtr lpSecurityAttributes);

        [StructLayout(LayoutKind.Sequential)]
        private struct MEMORYSTATUSEX
        {
            public uint dwLength;
            public uint dwMemoryLoad;
            public ulong ullTotalPhys;
            public ulong ullAvailPhys;
            public ulong ullTotalPageFile;
            public ulong ullAvailPageFile;
            public ulong ullTotalVirtual;
            public ulong ullAvailVirtual;
            public ulong ullAvailExtendedVirtual;
        }

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool GlobalMemoryStatusEx(ref MEMORYSTATUSEX lpBuffer);

        private static long GetTotalRamGb()
        {
            try
            {
                var mem = new MEMORYSTATUSEX { dwLength = (uint)Marshal.SizeOf(typeof(MEMORYSTATUSEX)) };
                if (GlobalMemoryStatusEx(ref mem))
                    return (long)(mem.ullTotalPhys / (1024UL * 1024UL * 1024UL));
            }
            catch { }
            return 16;
        }

        internal sealed class DiscoveredMap
        {
            internal string ModId;
            internal string MapDirName;
            internal string Folder;
            internal string Title;
            internal string Description;
            internal bool IsB42;
            internal bool HasVanillaLots;
            internal List<string> CellFiles = new List<string>();
            internal string ObjectsLua;
            internal string SpawnPointsLua;
            internal string WorldMapXml;
            internal string WorldMapAnnotationsLua;
            internal string StreetsXml;
            internal string WorldMapForestXml;
            internal string ForestPyramidZip;
            internal string BasementsLua;
        }

        internal static bool ShouldExcludeVanilla(List<DiscoveredMap> maps, out string standaloneTitle)
        {
            standaloneTitle = null;
            if (maps == null || maps.Count == 0) return false;
            var mode = CellMerger.LoadBaseWorldMode();
            if (mode == CellMerger.BaseWorldMode.OverlayVanilla)
                return false;
            if (mode == CellMerger.BaseWorldMode.Standalone)
            {
                var first = maps.FirstOrDefault(m => m.CellFiles.Count > 0) ?? maps[0];
                standaloneTitle = first.Title;
                return true;
            }
            // Auto mode: a map with >=10 cell files and no "lots=Muldraugh, KY" in map.info
            // is a standalone total-conversion map (e.g. Bryansk_Ultimate, Albacete KnoxMap).
            var standalone = maps.FirstOrDefault(m => m.CellFiles.Count >= 10 && !m.HasVanillaLots);
            if (standalone != null)
            {
                standaloneTitle = standalone.Title;
                return true;
            }
            return false;
        }

        private sealed class SpawnPoint
        {
            internal string Profession;
            internal int X;
            internal int Y;
            internal int Z;
        }

        internal static IEnumerable<string> Prepare(string forkRoot, string runtimeFolder, Catalog catalog,
            WorkshopMod[] resolved, out string summary)
        {
            summary = null;
            var rows = new List<string>();
            string mapsCacheDir = Path.Combine(runtimeFolder, "baked", "maps");
            var maps = DiscoverMaps(resolved);
            if (maps.Count == 0)
            {
                PruneOldMapCaches(mapsCacheDir, null);
                return rows;
            }

            var tileDefs = DiscoverModTileFiles(resolved, "*.tiles", true);
            var tileTextDefs = DiscoverModTileFiles(resolved, "*.tiles.txt", true);
            var tilePacks = DiscoverModTilePacks(resolved);
            var depthMaps = DiscoverModDepthMaps(resolved);
            var tileGeoms = DiscoverModTileFiles(resolved, "tileGeometry*.txt", false);
            var tileDepthAssigns = DiscoverModTileFiles(resolved, "tileDepthTextureAssignments*.txt", false);
            var spriteModels = DiscoverModTileFiles(resolved, "spriteModels*.txt", false);

            string pzrbak = Path.Combine(forkRoot, "pzrbak.exe");
            string stockMedia = catalog.StockFolders()
                .Select(f => Path.Combine(f, "media"))
                .FirstOrDefault(Directory.Exists);

            string standaloneTitle;
            bool standalone = ShouldExcludeVanilla(maps, out standaloneTitle);

            string cacheKey = ComputeCacheKey(pzrbak, forkRoot, maps, tileDefs, tileTextDefs, tilePacks,
                depthMaps, tileGeoms, tileDepthAssigns, spriteModels, standalone);
            PruneOldMapCaches(mapsCacheDir, cacheKey);
            string cacheRoot = Path.Combine(mapsCacheDir, cacheKey);
            string doneStamp = Path.Combine(cacheRoot, ".done");
            bool hasCells = maps.Any(m => m.CellFiles.Count > 0);
            bool bakedCells = false;

            if (hasCells && File.Exists(pzrbak) && stockMedia != null)
            {
                if (!File.Exists(doneStamp))
                {
                    bakedCells = RunPzrbakMapBake(forkRoot, pzrbak, stockMedia, maps, tileDefs, tileTextDefs,
                        tilePacks, depthMaps, tileGeoms, tileDepthAssigns, spriteModels, standalone, cacheRoot);
                    if (bakedCells)
                        File.WriteAllText(doneStamp, "ok\r\n", new UTF8Encoding(false));
                }
                else
                {
                    bakedCells = true;
                }
            }

            // Merge mod map spawn regions into data/town/spawns.txt when the bake succeeded (or for spawn-only mods).
            // Never overwrite stock spawns with standalone-only mod spawns if a cell bake failed, or the Spawn Select
            // screen will appear completely empty against the vanilla Kentucky fallback world.
            int addedRegions = 0;
            bool allowSpawnsMerge = bakedCells || !hasCells;
            if (allowSpawnsMerge)
            {
                string baseSpawns = Path.Combine(cacheRoot, "town", "spawns.txt");
                if (!File.Exists(baseSpawns))
                    baseSpawns = Path.Combine(forkRoot, "data", "town", "spawns.txt");
                if (File.Exists(baseSpawns))
                {
                    string outSpawns = Path.Combine(cacheRoot, "town", "spawns.txt");
                    Directory.CreateDirectory(Path.GetDirectoryName(outSpawns));
                    addedRegions = MergeSpawns(baseSpawns, outSpawns, maps, standalone && bakedCells);
                }
            }

            // Emit asset redirects for baked town/ and worldmap/ files (only when bake succeeded, plus merged spawns.txt).
            if (bakedCells)
            {
                foreach (string domain in new[] { "town", "worldmap", "worldgen", "textures" })
                {
                    string domainDir = Path.Combine(cacheRoot, domain);
                    if (!Directory.Exists(domainDir)) continue;
                    foreach (string file in Directory.GetFiles(domainDir, "*", SearchOption.AllDirectories))
                    {
                        string relFromCache = file.Substring(cacheRoot.Length + 1).Replace('\\', '/');
                        string targetAsset = "data/" + relFromCache;
                        string relFromFork = RelativePath(forkRoot, file);
                        if (relFromFork != null)
                            rows.Add("asset\t" + targetAsset + "\t" + relFromFork);
                    }
                }
            }
            else if (allowSpawnsMerge)
            {
                string outSpawns = Path.Combine(cacheRoot, "town", "spawns.txt");
                if (File.Exists(outSpawns))
                {
                    string relFromFork = RelativePath(forkRoot, outSpawns);
                    if (relFromFork != null)
                        rows.Add("asset\tdata/town/spawns.txt\t" + relFromFork);
                }
            }

            var parts = new List<string>();
            if (bakedCells)
                parts.Add(maps.Count + " map mod(s) baked");
            else if (hasCells)
                parts.Add("map bake incomplete (check pzrbak.log)");
            if (tileDefs.Count > 0 || tilePacks.Count > 0)
                parts.Add(tileDefs.Count + " tile def(s) / " + tilePacks.Count + " tile pack(s) merged");
            if (addedRegions > 0)
                parts.Add(addedRegions + " spawn region(s) added");
            if (parts.Count > 0)
                summary = "Maps: " + string.Join(", ", parts) + ".";
            return rows;
        }

        private static IEnumerable<string> ModMediaRoots(WorkshopMod mod)
        {
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var b42Roots = new List<string>();
            foreach (string layer in new[] { "common", mod.ContentVersion })
            {
                if (string.IsNullOrEmpty(layer)) continue;
                string media = Path.Combine(mod.Folder, layer, "media");
                if (Directory.Exists(media) && seen.Add(media))
                    b42Roots.Add(media);
            }
            if (b42Roots.Count > 0)
            {
                foreach (string m in b42Roots)
                    yield return m;
                yield break;
            }
            string legacyMedia = Path.Combine(mod.Folder, "media");
            if (Directory.Exists(legacyMedia) && seen.Add(legacyMedia))
                yield return legacyMedia;
        }

        private static List<string> DiscoverModTileFiles(WorkshopMod[] resolved, string pattern, bool includeTileDefsSubdir)
        {
            var byKey = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            var order = new List<string>();
            foreach (var mod in resolved)
            {
                int before = order.Count;
                foreach (string media in ModMediaRoots(mod))
                    CollectTileFilesInMedia(mod.Id, media, pattern, includeTileDefsSubdir, byKey, order);
                if (order.Count == before)
                {
                    string legacyMedia = Path.Combine(mod.Folder, "media");
                    if (Directory.Exists(legacyMedia))
                        CollectTileFilesInMedia(mod.Id, legacyMedia, pattern, includeTileDefsSubdir, byKey, order);
                }
            }
            return order.Select(k => byKey[k]).ToList();
        }

        private static void CollectTileFilesInMedia(string modId, string media, string pattern,
            bool includeTileDefsSubdir, Dictionary<string, string> byKey, List<string> order)
        {
            foreach (string f in Directory.GetFiles(media, pattern, SearchOption.AllDirectories))
            {
                string key = modId + "|" + Path.GetFileName(f);
                if (!byKey.ContainsKey(key)) order.Add(key);
                byKey[key] = f;
            }
        }

        private static List<string> DiscoverModTilePacks(WorkshopMod[] resolved)
        {
            var result = new List<string>();
            foreach (var mod in resolved)
            {
                var modPacks = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                foreach (string media in ModMediaRoots(mod))
                    CollectPacksInMedia(media, modPacks);
                if (modPacks.Count == 0)
                {
                    string legacyMedia = Path.Combine(mod.Folder, "media");
                    if (Directory.Exists(legacyMedia))
                        CollectPacksInMedia(legacyMedia, modPacks);
                }
                // If a mod provides both foo.pack (1x) and foo2x.pack (2x), keep only the 2x pack.
                foreach (var kv in modPacks)
                {
                    string stem = Path.GetFileNameWithoutExtension(kv.Key);
                    if (!stem.EndsWith("2x", StringComparison.OrdinalIgnoreCase) &&
                        (modPacks.ContainsKey(stem + "2x.pack") || modPacks.ContainsKey(stem + "_2x.pack") ||
                         modPacks.ContainsKey(stem + ".2x.pack")))
                        continue;
                    result.Add(kv.Value);
                }
            }
            return result;
        }

        private static void CollectPacksInMedia(string media, Dictionary<string, string> modPacks)
        {
            string tp = Path.Combine(media, "texturepacks");
            if (!Directory.Exists(tp)) return;
            foreach (string f in Directory.GetFiles(tp, "*.pack", SearchOption.AllDirectories))
            {
                string fn = Path.GetFileName(f);
                if (fn.StartsWith("UI", StringComparison.OrdinalIgnoreCase) ||
                    fn.StartsWith("RadioIcons", StringComparison.OrdinalIgnoreCase) ||
                    fn.StartsWith("WeatherFx", StringComparison.OrdinalIgnoreCase))
                    continue;
                modPacks[fn] = f;
            }
        }

        private static List<string> DiscoverModDepthMaps(WorkshopMod[] resolved)
        {
            var byName = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (var mod in resolved)
            {
                int before = byName.Count;
                foreach (string media in ModMediaRoots(mod))
                {
                    string dm = Path.Combine(media, "depthmaps");
                    if (!Directory.Exists(dm)) continue;
                    foreach (string f in Directory.GetFiles(dm, "*.png", SearchOption.AllDirectories))
                        byName[Path.GetFileName(f)] = f;
                }
                if (byName.Count == before)
                {
                    string legacyDm = Path.Combine(mod.Folder, "media", "depthmaps");
                    if (Directory.Exists(legacyDm))
                    {
                        foreach (string f in Directory.GetFiles(legacyDm, "*.png", SearchOption.AllDirectories))
                            byName[Path.GetFileName(f)] = f;
                    }
                }
            }
            return byName.Values.ToList();
        }

        // Merges both modern PZPK v1 and legacy v0 (no-magic, 0xDEADBEEF-terminated) .pack files into a single
        // canonical PZPK v1 file, deduplicating page names so B41/legacy community tile packs work cleanly.
        private static void MergeTexturePacks(string baseFile, List<string> extras, string outFile)
        {
            const uint PackMagic = 0x4b505a50; // "PZPK"
            const uint PackPageEnd = 0xdeadbeef;
            var sources = new List<string>();
            if (File.Exists(baseFile)) sources.Add(baseFile);
            sources.AddRange(extras);
            if (sources.Count == 0) return;

            Directory.CreateDirectory(Path.GetDirectoryName(outFile));
            var seenPages = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            uint totalPages = 0;

            using (var outFs = new FileStream(outFile, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
            using (var bw = new BinaryWriter(outFs, Encoding.UTF8, true))
            {
                bw.Write(PackMagic);
                bw.Write((uint)1);
                bw.Write((uint)0); // placeholder for totalPages

                foreach (string src in sources)
                {
                    try
                    {
                        using (var inFs = File.OpenRead(src))
                        using (var br = new BinaryReader(inFs, Encoding.UTF8, true))
                        {
                            if (inFs.Length < 8) continue;
                            uint prefix = br.ReadUInt32();
                            bool modern = prefix == PackMagic;
                            if (modern)
                            {
                                if (br.ReadUInt32() != 1) continue;
                                prefix = br.ReadUInt32();
                            }
                            if (prefix > 8192) continue;

                            for (uint p = 0; p < prefix; p++)
                            {
                                int nameLen = br.ReadInt32();
                                if (nameLen < 0 || nameLen > 4096) break;
                                byte[] nameBytes = br.ReadBytes(nameLen);
                                string pageName = Encoding.UTF8.GetString(nameBytes);
                                int entries = br.ReadInt32();
                                int mask = br.ReadInt32();
                                if (entries < 0 || entries > 200000) break;

                                long entriesStart = inFs.Position;
                                for (int e = 0; e < entries; e++)
                                {
                                    int enLen = br.ReadInt32();
                                    if (enLen < 0 || enLen > 4096) throw new InvalidDataException();
                                    inFs.Seek(enLen + 32L, SeekOrigin.Current);
                                }
                                long entriesBytesLen = inFs.Position - entriesStart;

                                long pngStart;
                                int pngLen;
                                if (modern)
                                {
                                    pngLen = br.ReadInt32();
                                    if (pngLen < 33 || pngLen > 64 * 1024 * 1024) throw new InvalidDataException();
                                    pngStart = inFs.Position;
                                    inFs.Seek(pngLen, SeekOrigin.Current);
                                }
                                else
                                {
                                    pngStart = inFs.Position;
                                    if (br.ReadUInt64() != 0x0a1a0a0d474e5089UL) throw new InvalidDataException();
                                    while (true)
                                    {
                                        uint chunkLen = ReadBE32(br);
                                        uint chunkType = br.ReadUInt32();
                                        inFs.Seek((long)chunkLen + 4L, SeekOrigin.Current);
                                        if (chunkType == 0x444e4549 && chunkLen == 0) break; // IEND
                                    }
                                    pngLen = checked((int)(inFs.Position - pngStart));
                                    if (br.ReadUInt32() != PackPageEnd) throw new InvalidDataException();
                                }

                                if (!seenPages.Add(pageName))
                                {
                                    // Rename colliding page names (e.g. mods packing pages named "Tiles2x0" or "page0")
                                    // instead of dropping them — pzrbak indexes tiles by entry name, not page name.
                                    pageName = pageName + "__m" + totalPages;
                                    seenPages.Add(pageName);
                                    nameBytes = Encoding.UTF8.GetBytes(pageName);
                                }

                                long afterPage = inFs.Position;

                                // Check PNG IHDR dimensions; pzrbak's town_bc7 rejects pages >1024x1024.
                                // Automatically shelf-split oversized mod pages (e.g. LV200Airliner 1024x2048)
                                // into <=1024x1024 sub-pages so every tile works AND BC7 compression succeeds.
                                inFs.Seek(pngStart + 16, SeekOrigin.Begin);
                                uint pngW = ReadBE32(br);
                                uint pngH = ReadBE32(br);

                                if (pngW > 1024 || pngH > 1024)
                                {
                                    uint added = WriteSplitPackPages(inFs, br, entriesStart, entries, mask,
                                        pngStart, pngLen, pageName, seenPages, bw, outFs, totalPages);
                                    if (added > 0)
                                    {
                                        totalPages += added;
                                        inFs.Seek(afterPage, SeekOrigin.Begin);
                                        continue;
                                    }
                                }

                                bw.Write(nameBytes.Length);
                                bw.Write(nameBytes);
                                bw.Write(entries);
                                bw.Write(mask);

                                inFs.Seek(entriesStart, SeekOrigin.Begin);
                                CopyExact(inFs, outFs, entriesBytesLen);
                                bw.Write(pngLen);
                                inFs.Seek(pngStart, SeekOrigin.Begin);
                                CopyExact(inFs, outFs, pngLen);

                                inFs.Seek(afterPage, SeekOrigin.Begin);
                                totalPages++;
                            }
                        }
                    }
                    catch { }
                }

                bw.Flush();
                outFs.Seek(8, SeekOrigin.Begin);
                bw.Write(totalPages);
            }
        }

        private sealed class PackEntry
        {
            internal byte[] NameBytes;
            internal int X, Y, W, H, Ox, Oy, Ow, Oh;
            internal int NewX, NewY;
        }

        private static uint WriteSplitPackPages(FileStream inFs, BinaryReader br, long entriesStart, int entryCount,
            int mask, long pngStart, int pngLen, string baseName, HashSet<string> seenPages,
            BinaryWriter bw, FileStream outFs, uint pageCounter)
        {
            const int MaxDim = 1024;
            try
            {
                inFs.Seek(entriesStart, SeekOrigin.Begin);
                var list = new List<PackEntry>(entryCount);
                for (int i = 0; i < entryCount; i++)
                {
                    int len = br.ReadInt32();
                    byte[] nb = br.ReadBytes(len);
                    var pe = new PackEntry {
                        NameBytes = nb,
                        X = br.ReadInt32(), Y = br.ReadInt32(),
                        W = br.ReadInt32(), H = br.ReadInt32(),
                        Ox = br.ReadInt32(), Oy = br.ReadInt32(),
                        Ow = br.ReadInt32(), Oh = br.ReadInt32()
                    };
                    if (pe.W > 0 && pe.H > 0 && pe.W <= MaxDim && pe.H <= MaxDim)
                        list.Add(pe);
                }
                if (list.Count == 0) return 0;

                inFs.Seek(pngStart, SeekOrigin.Begin);
                byte[] pngBytes = br.ReadBytes(pngLen);
                if (pngBytes.Length != pngLen) return 0;

                // Sort tallest-first for tight shelf packing into <=1024x1024 pages.
                list.Sort((a, b) => b.H != a.H ? b.H.CompareTo(a.H) : b.W.CompareTo(a.W));

                var buckets = new List<List<PackEntry>>();
                var bucketSizes = new List<Size>();
                var cur = new List<PackEntry>();
                int curX = 0, curY = 0, shelfH = 0, usedW = 0, usedH = 0;

                foreach (var pe in list)
                {
                    if (curX + pe.W > MaxDim)
                    {
                        curY += shelfH;
                        curX = 0;
                        shelfH = 0;
                    }
                    if (curY + pe.H > MaxDim)
                    {
                        buckets.Add(cur);
                        bucketSizes.Add(new Size(Math.Max(4, usedW), Math.Max(4, usedH)));
                        cur = new List<PackEntry>();
                        curX = 0; curY = 0; shelfH = 0; usedW = 0; usedH = 0;
                    }
                    pe.NewX = curX;
                    pe.NewY = curY;
                    cur.Add(pe);
                    curX += pe.W;
                    if (pe.H > shelfH) shelfH = pe.H;
                    if (curX > usedW) usedW = curX;
                    if (curY + shelfH > usedH) usedH = curY + shelfH;
                }
                if (cur.Count > 0)
                {
                    buckets.Add(cur);
                    bucketSizes.Add(new Size(Math.Max(4, usedW), Math.Max(4, usedH)));
                }

                uint emitted = 0;
                using (var ms = new MemoryStream(pngBytes))
                using (var srcBmp = new Bitmap(ms))
                {
                    for (int b = 0; b < buckets.Count; b++)
                    {
                        var group = buckets[b];
                        var sz = bucketSizes[b];
                        byte[] subPng;
                        using (var dstBmp = new Bitmap(sz.Width, sz.Height, PixelFormat.Format32bppArgb))
                        {
                            using (var g = Graphics.FromImage(dstBmp))
                            {
                                g.CompositingMode = CompositingMode.SourceCopy;
                                g.InterpolationMode = InterpolationMode.NearestNeighbor;
                                g.PixelOffsetMode = PixelOffsetMode.Half;
                                g.Clear(Color.Transparent);
                                foreach (var pe in group)
                                {
                                    g.DrawImage(srcBmp,
                                        new Rectangle(pe.NewX, pe.NewY, pe.W, pe.H),
                                        new Rectangle(pe.X, pe.Y, pe.W, pe.H),
                                        GraphicsUnit.Pixel);
                                }
                            }
                            using (var outPng = new MemoryStream())
                            {
                                dstBmp.Save(outPng, ImageFormat.Png);
                                subPng = outPng.ToArray();
                            }
                        }

                        string subName = baseName + "_s" + b;
                        while (!seenPages.Add(subName))
                            subName = baseName + "_s" + b + "_" + (pageCounter + emitted);
                        byte[] subNameBytes = Encoding.UTF8.GetBytes(subName);

                        bw.Write(subNameBytes.Length);
                        bw.Write(subNameBytes);
                        bw.Write(group.Count);
                        bw.Write(mask);
                        foreach (var pe in group)
                        {
                            bw.Write(pe.NameBytes.Length);
                            bw.Write(pe.NameBytes);
                            bw.Write(pe.NewX);
                            bw.Write(pe.NewY);
                            bw.Write(pe.W);
                            bw.Write(pe.H);
                            bw.Write(pe.Ox);
                            bw.Write(pe.Oy);
                            bw.Write(pe.Ow);
                            bw.Write(pe.Oh);
                        }
                        bw.Write(subPng.Length);
                        bw.Write(subPng);
                        emitted++;
                    }
                }
                return emitted;
            }
            catch
            {
                return 0;
            }
        }

        private static uint ReadBE32(BinaryReader br)
        {
            byte[] b = br.ReadBytes(4);
            if (b.Length != 4) throw new EndOfStreamException();
            return ((uint)b[0] << 24) | ((uint)b[1] << 16) | ((uint)b[2] << 8) | b[3];
        }

        private static void CopyExact(Stream src, Stream dst, long count)
        {
            var buf = new byte[65536];
            long left = count;
            while (left > 0)
            {
                int n = src.Read(buf, 0, (int)Math.Min(buf.Length, left));
                if (n <= 0) throw new EndOfStreamException();
                dst.Write(buf, 0, n);
                left -= n;
            }
        }

        private static string TryExtractCellKey(string fileName)
        {
            if (fileName.EndsWith(".lotheader", StringComparison.OrdinalIgnoreCase))
                return fileName.Substring(0, fileName.Length - ".lotheader".Length);
            if (fileName.StartsWith("world_", StringComparison.OrdinalIgnoreCase) &&
                fileName.EndsWith(".lotpack", StringComparison.OrdinalIgnoreCase))
                return fileName.Substring("world_".Length, fileName.Length - "world_".Length - ".lotpack".Length);
            return null;
        }

        internal static Dictionary<string, List<CellMerger.CellLayerInput>> GroupCellLayers(
            List<DiscoveredMap> maps, out List<string> chunkDataFiles)
        {
            var byCell = new Dictionary<string, List<CellMerger.CellLayerInput>>(StringComparer.OrdinalIgnoreCase);
            chunkDataFiles = new List<string>();

            foreach (var dm in maps)
            {
                var headers = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                var packs = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                foreach (string f in dm.CellFiles)
                {
                    string fn = Path.GetFileName(f);
                    if (fn.EndsWith(".lotheader", StringComparison.OrdinalIgnoreCase))
                    {
                        string key = TryExtractCellKey(fn);
                        if (!string.IsNullOrEmpty(key)) headers[key] = f;
                    }
                    else if (fn.EndsWith(".lotpack", StringComparison.OrdinalIgnoreCase))
                    {
                        string key = TryExtractCellKey(fn);
                        if (!string.IsNullOrEmpty(key)) packs[key] = f;
                    }
                    else
                    {
                        chunkDataFiles.Add(f);
                    }
                }

                var allKeys = new HashSet<string>(headers.Keys, StringComparer.OrdinalIgnoreCase);
                allKeys.UnionWith(packs.Keys);
                foreach (string key in allKeys)
                {
                    List<CellMerger.CellLayerInput> list;
                    if (!byCell.TryGetValue(key, out list))
                    {
                        list = new List<CellMerger.CellLayerInput>();
                        byCell[key] = list;
                    }
                    string h, p;
                    headers.TryGetValue(key, out h);
                    packs.TryGetValue(key, out p);
                    list.Add(new CellMerger.CellLayerInput
                    {
                        ModId = dm.ModId + "/" + dm.MapDirName,
                        HeaderPath = h,
                        PackPath = p
                    });
                }
            }
            return byCell;
        }

        private static void StageAndMergeCells(string stockMuldraugh, string stagedMuldraugh,
            List<DiscoveredMap> maps, bool standalone, string cacheRoot)
        {
            List<string> chunkDataFiles;
            var byCell = GroupCellLayers(maps, out chunkDataFiles);
            var policies = CellMerger.LoadPolicies();

            var mergeLog = new StringBuilder();
            int mergedCount = 0;

            foreach (var kv in byCell)
            {
                string key = kv.Key;
                var layers = kv.Value;
                string outHeader = Path.Combine(stagedMuldraugh, key + ".lotheader");
                string outPack = Path.Combine(stagedMuldraugh, "world_" + key + ".lotpack");

                if (layers.Count >= 2 && layers.All(l => !string.IsNullOrEmpty(l.HeaderPath) && !string.IsNullOrEmpty(l.PackPath)))
                {
                    // Remove any stock hardlinks before writing newly merged binaries.
                    if (File.Exists(outHeader)) File.Delete(outHeader);
                    if (File.Exists(outPack)) File.Delete(outPack);

                    string vanillaHeader = standalone ? null : Path.Combine(stockMuldraugh, key + ".lotheader");
                    string vanillaPack = standalone ? null : Path.Combine(stockMuldraugh, "world_" + key + ".lotpack");
                    CellMerger.MapOverlapPolicy policy;
                    policies.TryGetValue(key, out policy);
                    CellMerger.MergeStats stats;
                    if (CellMerger.MergeCell(vanillaHeader, vanillaPack, layers, outHeader, outPack, out stats, policy))
                    {
                        mergedCount++;
                        string perMod = string.Join(", ", stats.ChunksByMod.Select(x => x.Key + "=" + x.Value));
                        string policyTag = policy != null && policy.Mode != CellMerger.OverlapMode.AutoMerge
                            ? " policy=" + policy.Mode + "(" + policy.PreferredMod + ")"
                            : "";
                        mergeLog.AppendLine("Merged shared cell " + key + ": vanilla=" + stats.VanillaChunks +
                            ", mod=" + stats.MergedModChunks + ", conflicts=" + stats.ConflictChunks +
                            policyTag + " [" + perMod + "]");
                        continue;
                    }
                    mergeLog.AppendLine("Fallback last-mod-wins for cell " + key + " (incompatible grid/format)");
                }

                // Single-owner cell (or fallback): zero-cost hardlink/copy in load order.
                foreach (var layer in layers)
                {
                    if (!string.IsNullOrEmpty(layer.HeaderPath))
                    {
                        if (File.Exists(outHeader)) File.Delete(outHeader);
                        LinkOrCopy(layer.HeaderPath, outHeader);
                    }
                    if (!string.IsNullOrEmpty(layer.PackPath))
                    {
                        if (File.Exists(outPack)) File.Delete(outPack);
                        LinkOrCopy(layer.PackPath, outPack);
                    }
                }
            }

            foreach (string cd in chunkDataFiles)
            {
                string dest = Path.Combine(stagedMuldraugh, Path.GetFileName(cd));
                if (File.Exists(dest)) File.Delete(dest);
                LinkOrCopy(cd, dest);
            }

            if (mergedCount > 0 || mergeLog.Length > 0)
            {
                try
                {
                    Directory.CreateDirectory(cacheRoot);
                    File.WriteAllText(Path.Combine(cacheRoot, "cell-merge.log"), mergeLog.ToString(), new UTF8Encoding(false));
                }
                catch { }
            }
        }

        private static void MergeWorldMapXml(string stockXmlPath, List<DiscoveredMap> maps)
        {
            var modXmls = maps
                .Select(m => !string.IsNullOrEmpty(m.WorldMapXml) ? m.WorldMapXml : Path.Combine(m.Folder, "worldmap.xml"))
                .Where(File.Exists)
                .ToList();
            if (modXmls.Count == 0) return;

            var cellRx = new Regex(@"<cell\s+x=""(-?\d+)""\s+y=""(-?\d+)""[^>]*>[\s\S]*?</cell>", RegexOptions.Compiled);
            var modCells = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (string xmlPath in modXmls)
            {
                try
                {
                    string txt = ReadMapText(xmlPath);
                    foreach (Match m in cellRx.Matches(txt))
                        modCells[m.Groups[1].Value + "," + m.Groups[2].Value] = m.Value;
                }
                catch { }
            }
            if (modCells.Count == 0) return;

            string baseText = File.Exists(stockXmlPath)
                ? File.ReadAllText(stockXmlPath, Encoding.UTF8)
                : "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<world version=\"1.0\">\n</world>\n";

            var replaced = new HashSet<string>(StringComparer.Ordinal);
            string merged = cellRx.Replace(baseText, m =>
            {
                string key = m.Groups[1].Value + "," + m.Groups[2].Value;
                string rep;
                if (modCells.TryGetValue(key, out rep))
                {
                    replaced.Add(key);
                    return rep;
                }
                return m.Value;
            });

            var extras = new StringBuilder();
            foreach (var kv in modCells)
            {
                if (!replaced.Contains(kv.Key))
                    extras.AppendLine(" " + kv.Value);
            }
            if (extras.Length > 0)
            {
                int close = merged.LastIndexOf("</world>", StringComparison.OrdinalIgnoreCase);
                if (close >= 0)
                    merged = merged.Insert(close, extras.ToString());
                else
                    merged += extras.ToString();
            }
            if (File.Exists(stockXmlPath)) File.Delete(stockXmlPath);
            File.WriteAllText(stockXmlPath, merged, new UTF8Encoding(false));
        }

        private static void MergeObjectsLua(string stockObjectsPath, List<DiscoveredMap> maps)
        {
            var modObjs = maps
                .Select(m => m.ObjectsLua)
                .Where(p => !string.IsNullOrEmpty(p) && File.Exists(p))
                .ToList();
            if (modObjs.Count == 0 || !File.Exists(stockObjectsPath)) return;

            var additions = new StringBuilder();
            foreach (string objPath in modObjs)
            {
                try
                {
                    string txt = ReadMapText(objPath);
                    int open = txt.IndexOf('{');
                    int close = txt.LastIndexOf('}');
                    if (open < 0 || close <= open) continue;
                    string body = txt.Substring(open + 1, close - open - 1).Trim();
                    if (body.Length == 0) continue;
                    additions.AppendLine("  " + body.TrimEnd(',') + ",");
                }
                catch { }
            }
            if (additions.Length == 0) return;

            string baseText = File.ReadAllText(stockObjectsPath, Encoding.UTF8);
            int lastClose = baseText.LastIndexOf('}');
            if (lastClose < 0) return;
            // Ensure preceding entry ends with a comma before appending custom map zones.
            int prev = lastClose - 1;
            while (prev >= 0 && char.IsWhiteSpace(baseText[prev])) prev--;
            string sep = (prev >= 0 && baseText[prev] != ',' && baseText[prev] != '{') ? ",\n" : "\n";
            string merged = baseText.Insert(lastClose, sep + additions.ToString());
            File.Delete(stockObjectsPath);
            File.WriteAllText(stockObjectsPath, merged, new UTF8Encoding(false));
        }

        // Appends binary tdef v1 (.tiles) AND text (.tiles.txt) sheets to newtiledefinitions.tiles.txt
        // (the text file pzrbak reads), skipping tilesets already defined in stock.
        private static void MergeTileDefinitionsText(string stockTxtPath, List<string> tileDefs, List<string> tileTextDefs, string outTxtPath)
        {
            if (!File.Exists(stockTxtPath)) return;
            string stockText = File.ReadAllText(stockTxtPath, Encoding.UTF8);
            var existingSheets = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (Match m in Regex.Matches(stockText, @"(?m)^\s*file\s*=\s*(\S+)"))
                existingSheets.Add(m.Groups[1].Value.Trim());

            var tileStrings = Encoding.GetEncoding(28591);
            var sb = new StringBuilder(stockText.Length + 65536);
            sb.Append(stockText);
            if (!stockText.EndsWith("\n", StringComparison.Ordinal))
                sb.AppendLine();

            // First append any mod text *.tiles.txt tilesets (e.g. Erikas_Tiles.tiles.txt).
            var tsStartRx = new Regex(@"(?m)^\s*tileset\s*$");
            var fileFieldRx = new Regex(@"(?m)^\s*file\s*=\s*(\S+)");
            foreach (string txtPath in tileTextDefs)
            {
                try
                {
                    string content = File.ReadAllText(txtPath, Encoding.UTF8);
                    var matches = tsStartRx.Matches(content);
                    for (int i = 0; i < matches.Count; i++)
                    {
                        int start = matches[i].Index;
                        int end = (i + 1 < matches.Count) ? matches[i + 1].Index : content.Length;
                        string block = content.Substring(start, end - start).Trim();
                        var fm = fileFieldRx.Match(block);
                        if (!fm.Success) continue;
                        string sheet = fm.Groups[1].Value.Trim();
                        if (existingSheets.Add(sheet))
                            sb.AppendLine(block);
                    }
                }
                catch { }
            }

            int nextId = 50000;
            foreach (string src in tileDefs)
            {
                try
                {
                    using (var fs = File.OpenRead(src))
                    using (var br = new BinaryReader(fs, tileStrings, true))
                    {
                        if (fs.Length < 12) continue;
                        if (br.ReadUInt32() != 0x66656474u) continue; // "tdef"
                        if (br.ReadInt32() != 1) continue;
                        int sheets = br.ReadInt32();
                        if (sheets < 0 || sheets > 20000) continue;
                        for (int s = 0; s < sheets; s++)
                        {
                            string name = ReadTdefLine(br, tileStrings);
                            ReadTdefLine(br, tileStrings); // source sheet filename
                            int width = br.ReadInt32();
                            int height = br.ReadInt32();
                            int id = br.ReadInt32();
                            int count = br.ReadInt32();
                            if (width < 1 || width > 65535 || height < 1 || height > 65535 || count < 0 || count > 65535)
                                break;

                            bool emit = !string.IsNullOrWhiteSpace(name) && existingSheets.Add(name);
                            if (emit)
                            {
                                sb.AppendLine("tileset");
                                sb.AppendLine("{");
                                sb.Append("    file = ").AppendLine(name);
                                sb.Append("    size = ").Append(width).Append(',').AppendLine(height.ToString(CultureInfo.InvariantCulture));
                                sb.Append("    id = ").AppendLine((id > 0 ? id : nextId++).ToString(CultureInfo.InvariantCulture));
                            }
                            for (int idx = 0; idx < count; idx++)
                            {
                                int propCount = br.ReadInt32();
                                if (propCount < 0 || propCount > 2048) throw new InvalidDataException();
                                var props = emit && propCount > 0 ? new List<KeyValuePair<string, string>>(propCount) : null;
                                for (int k = 0; k < propCount; k++)
                                {
                                    string pk = ReadTdefLine(br, tileStrings);
                                    string pv = ReadTdefLine(br, tileStrings);
                                    if (props != null && pk.Length > 0)
                                        props.Add(new KeyValuePair<string, string>(pk, pv));
                                }
                                if (props != null && props.Count > 0)
                                {
                                    int tx = idx % width;
                                    int ty = idx / width;
                                    sb.Append("    // ").Append(name).Append('_').AppendLine(idx.ToString(CultureInfo.InvariantCulture));
                                    sb.AppendLine("    tile");
                                    sb.AppendLine("    {");
                                    sb.Append("        xy = ").Append(tx).Append(',').AppendLine(ty.ToString(CultureInfo.InvariantCulture));
                                    foreach (var kv in props)
                                        sb.Append("        ").Append(kv.Key).Append(" = ").AppendLine(kv.Value);
                                    sb.AppendLine("    }");
                                }
                            }
                            if (emit)
                                sb.AppendLine("}");
                        }
                    }
                }
                catch { }
            }

            if (File.Exists(outTxtPath)) File.Delete(outTxtPath);
            File.WriteAllText(outTxtPath, sb.ToString(), new UTF8Encoding(false));
        }

        private static void MergeTilesetBlocks(string stockPath, List<string> modPaths, string outPath)
        {
            if (!File.Exists(stockPath) || modPaths.Count == 0) return;
            string stockText = File.ReadAllText(stockPath, Encoding.UTF8);
            var existing = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (Match m in Regex.Matches(stockText, @"(?m)^\s*name\s*=\s*([^,\r\n]+)"))
                existing.Add(m.Groups[1].Value.Trim());

            var additions = new StringBuilder();
            var tsRx = new Regex(@"(?m)^\s*tileset\b");
            var nameRx = new Regex(@"(?m)^\s*name\s*=\s*([^,\r\n]+)");
            foreach (string path in modPaths)
            {
                try
                {
                    string txt = File.ReadAllText(path, Encoding.UTF8);
                    int lastOuter = txt.LastIndexOf('}');
                    if (lastOuter <= 0) continue;
                    string inner = txt.Substring(0, lastOuter);
                    var matches = tsRx.Matches(inner);
                    for (int i = 0; i < matches.Count; i++)
                    {
                        int start = matches[i].Index;
                        int end = (i + 1 < matches.Count) ? matches[i + 1].Index : inner.Length;
                        string block = inner.Substring(start, end - start).Trim();
                        var nm = nameRx.Match(block);
                        if (!nm.Success) continue;
                        string name = nm.Groups[1].Value.Trim();
                        if (existing.Add(name))
                            additions.AppendLine("    " + block);
                    }
                }
                catch { }
            }
            if (additions.Length == 0) return;

            int close = stockText.LastIndexOf('}');
            if (close < 0) return;
            string merged = stockText.Insert(close, "\n" + additions.ToString());
            if (File.Exists(outPath)) File.Delete(outPath);
            File.WriteAllText(outPath, merged, new UTF8Encoding(false));
        }

        private static void MergeTileDepthAssignments(string stockPath, string stockMedia, List<string> modPaths,
            List<string> depthMaps, List<string> tileDefs, List<string> tileTextDefs, string outPath)
        {
            if (!File.Exists(stockPath)) return;
            bool hasCustomTiles = (tileDefs != null && tileDefs.Count > 0) || (tileTextDefs != null && tileTextDefs.Count > 0);
            if ((modPaths == null || modPaths.Count == 0) && !hasCustomTiles) return;

            string stockText = File.ReadAllText(stockPath, Encoding.UTF8);
            var entryRx = new Regex(@"(?m)^\s*([A-Za-z0-9_.\-]+)\s*=\s*([A-Za-z0-9_.\-]+)\s*,?");
            var existing = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (Match m in entryRx.Matches(stockText))
            {
                string key = m.Groups[1].Value.Trim();
                if (!key.Equals("VERSION", StringComparison.OrdinalIgnoreCase))
                    existing.Add(key);
            }

            var additions = new StringBuilder();
            if (modPaths != null)
            {
                foreach (string path in modPaths)
                {
                    try
                    {
                        string txt = File.ReadAllText(path, Encoding.UTF8);
                        foreach (Match m in entryRx.Matches(txt))
                        {
                            string key = m.Groups[1].Value.Trim();
                            string val = m.Groups[2].Value.Trim();
                            if (key.Length == 0 || val.Length == 0 ||
                                key.Equals("VERSION", StringComparison.OrdinalIgnoreCase))
                                continue;
                            if (existing.Add(key))
                                additions.Append("    ").Append(key).Append(" = ").Append(val).AppendLine(",");
                        }
                    }
                    catch { }
                }
            }

            // Collect tileset names that already ship their own DEPTH_<tileset>.png (stock or mod),
            // so we never override real per-tile depth maps with generic preset_depthmaps_01_*.
            var existingDepthSheets = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            Action<string> registerDepthFile = filePath =>
            {
                string fn = Path.GetFileNameWithoutExtension(filePath);
                if (fn != null && fn.StartsWith("DEPTH_", StringComparison.OrdinalIgnoreCase) && fn.Length > 6)
                    existingDepthSheets.Add(fn.Substring(6));
            };
            if (!string.IsNullOrEmpty(stockMedia))
            {
                string stockDm = Path.Combine(stockMedia, "depthmaps");
                if (Directory.Exists(stockDm))
                {
                    foreach (string f in Directory.GetFiles(stockDm, "DEPTH_*.png"))
                        registerDepthFile(f);
                }
            }
            if (depthMaps != null)
            {
                foreach (string f in depthMaps)
                    registerDepthFile(f);
            }

            // Auto-assign stock B42 preset_depthmaps_01_* entries ONLY to custom mod wall/roof/floor/window/door tiles
            // that have neither a DEPTH_<tileset>.png nor an explicit tileDepthTextureAssignments entry.
            if (hasCustomTiles)
                AppendAutoDepthAssignments(tileDefs, tileTextDefs, existingDepthSheets, existing, additions);

            if (additions.Length == 0) return;

            int close = stockText.LastIndexOf('}');
            if (close < 0) return;
            string merged = stockText.Insert(close, "\n" + additions.ToString());
            if (File.Exists(outPath)) File.Delete(outPath);
            File.WriteAllText(outPath, merged, new UTF8Encoding(false));
        }

        private static string InferPresetDepthMap(string tilesetName, HashSet<string> props)
        {
            if (props.Contains("WallNW") || props.Contains("WallNWTrans") || props.Contains("UnbreakableWindowNW"))
                return "preset_depthmaps_01_6";
            if (props.Contains("WallSE"))
                return "preset_depthmaps_01_7";
            if (props.Contains("WallW") || props.Contains("WallWTrans") ||
                props.Contains("WindowW") || props.Contains("windowFW") || props.Contains("windowW") ||
                props.Contains("UnbreakableWindowW") ||
                props.Contains("DoorWallW") || props.Contains("DoorWallWTrans") ||
                props.Contains("doorW") || props.Contains("doorFrW"))
                return "preset_depthmaps_01_4";
            if (props.Contains("WallN") || props.Contains("WallNTrans") ||
                props.Contains("WindowN") || props.Contains("windowFN") || props.Contains("windowN") ||
                props.Contains("UnbreakableWindowN") ||
                props.Contains("DoorWallN") || props.Contains("DoorWallNTrans") ||
                props.Contains("doorN") || props.Contains("doorFrN"))
                return "preset_depthmaps_01_5";
            if (props.Contains("WestRoofB") || props.Contains("WestRoofM") || props.Contains("WestRoofT") ||
                tilesetName.IndexOf("roof", StringComparison.OrdinalIgnoreCase) >= 0)
                return null; // Wall presets flatten sloped roofs. Keep a real DEPTH_roofs sheet when the mod ships one.
            if (props.Contains("solidfloor") || props.Contains("FloorOverlay") || props.Contains("FloorMaterial"))
                return "preset_depthmaps_01_0";
            return null;
        }

        private static void AppendAutoDepthAssignments(List<string> tileDefs, List<string> tileTextDefs,
            HashSet<string> existingDepthSheets, HashSet<string> existing, StringBuilder additions)
        {
            var tileStrings = Encoding.GetEncoding(28591);
            if (tileDefs != null)
            {
                foreach (string path in tileDefs)
                {
                    try
                    {
                        using (var fs = File.OpenRead(path))
                        using (var br = new BinaryReader(fs, tileStrings, true))
                        {
                            byte[] hdr = br.ReadBytes(4);
                            if (hdr.Length < 4 || Encoding.ASCII.GetString(hdr) != "tdef") continue;
                            uint ver = br.ReadUInt32();
                            uint count = br.ReadUInt32();
                            if (ver > 16 || count > 100000) continue;
                            for (uint i = 0; i < count; i++)
                            {
                                string tsName = ReadTdefLine(br, tileStrings);
                                ReadTdefLine(br, tileStrings); // source sheet
                                br.ReadInt32(); // cols
                                br.ReadInt32(); // rows
                                br.ReadInt32(); // sheet id
                                int tileCount = br.ReadInt32();
                                if (tileCount < 0 || tileCount > 100000) break;
                                bool hasOwnDepthSheet = !string.IsNullOrEmpty(tsName) && existingDepthSheets.Contains(tsName);
                                for (int t = 0; t < tileCount; t++)
                                {
                                    int propCount = br.ReadInt32();
                                    if (propCount < 0 || propCount > 10000) break;
                                    var props = hasOwnDepthSheet ? null : new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                                    for (int p = 0; p < propCount; p++)
                                    {
                                        string pk = ReadTdefLine(br, tileStrings);
                                        ReadTdefLine(br, tileStrings);
                                        if (props != null && pk.Length > 0) props.Add(pk);
                                    }
                                    if (hasOwnDepthSheet || props == null || props.Count == 0 || string.IsNullOrEmpty(tsName)) continue;
                                    string tileKey = tsName + "_" + t;
                                    if (existing.Contains(tileKey)) continue;
                                    string preset = InferPresetDepthMap(tsName, props);
                                    if (preset != null && existing.Add(tileKey))
                                        additions.Append("    ").Append(tileKey).Append(" = ").Append(preset).AppendLine(",");
                                }
                            }
                        }
                    }
                    catch { }
                }
            }

            if (tileTextDefs != null)
            {
                var nameRx = new Regex(@"(?m)^\s*(?:file|name)\s*=\s*([^\r\n]+)");
                var sizeRx = new Regex(@"(?m)^\s*size\s*=\s*(\d+)\s*,\s*(\d+)");
                var xyRx = new Regex(@"(?m)^\s*xy\s*=\s*(\d+)\s*,\s*(\d+)");
                var tileRx = new Regex(@"(?m)^\s*tile\s*=\s*(\d+)\s*$");
                var propRx = new Regex(@"(?m)^\s*([A-Za-z0-9_.\-]+)\s*=");
                foreach (string path in tileTextDefs)
                {
                    try
                    {
                        string text = File.ReadAllText(path, tileStrings);
                        string currentTs = null;
                        int currentWidth = 8;
                        int currentTile = -1;
                        bool inTileBlock = false;
                        var props = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                        Action flush = () =>
                        {
                            if (currentTs != null && !existingDepthSheets.Contains(currentTs) && currentTile >= 0 && props.Count > 0)
                            {
                                string tileKey = currentTs + "_" + currentTile;
                                if (!existing.Contains(tileKey))
                                {
                                    string preset = InferPresetDepthMap(currentTs, props);
                                    if (preset != null && existing.Add(tileKey))
                                        additions.Append("    ").Append(tileKey).Append(" = ").Append(preset).AppendLine(",");
                                }
                            }
                            props.Clear();
                            currentTile = -1;
                            inTileBlock = false;
                        };
                        foreach (string raw in text.Split('\n'))
                        {
                            string line = raw.Trim();
                            if (line == "tileset") { flush(); currentTs = null; currentWidth = 8; continue; }
                            if (line == "tile") { flush(); inTileBlock = true; continue; }
                            var nm = nameRx.Match(line);
                            if (nm.Success && !inTileBlock && currentTile < 0) { currentTs = nm.Groups[1].Value.Trim(); continue; }
                            var sm = sizeRx.Match(line);
                            if (sm.Success && !inTileBlock) { int w; if (int.TryParse(sm.Groups[1].Value, out w) && w > 0) currentWidth = w; continue; }
                            var xm = xyRx.Match(line);
                            if (xm.Success && inTileBlock)
                            {
                                int tx, ty;
                                if (int.TryParse(xm.Groups[1].Value, out tx) && int.TryParse(xm.Groups[2].Value, out ty))
                                    currentTile = ty * currentWidth + tx;
                                continue;
                            }
                            var tm = tileRx.Match(line);
                            if (tm.Success) { flush(); int.TryParse(tm.Groups[1].Value, out currentTile); inTileBlock = true; continue; }
                            if (line == "}") { flush(); continue; }
                            if (inTileBlock && currentTile >= 0)
                            {
                                var pm = propRx.Match(line);
                                if (pm.Success) props.Add(pm.Groups[1].Value.Trim());
                            }
                        }
                        flush();
                    }
                    catch { }
                }
            }
        }

        private static string ReadTdefLine(BinaryReader br, Encoding enc)
        {
            var bytes = new List<byte>(64);
            while (bytes.Count < 4096)
            {
                byte c = br.ReadByte();
                if (c == (byte)'\n')
                    return enc.GetString(bytes.ToArray()).TrimEnd('\r');
                bytes.Add(c);
            }
            throw new InvalidDataException();
        }

        // Merges binary tdef (.tiles) files: [4-byte magic][uint32 ver][uint32 count][records...].
        private static void MergeChunkedBinary(string magic, string baseFile, List<string> extras, string outFile)
        {
            byte[] expected = Encoding.ASCII.GetBytes(magic);
            uint version = 1;
            uint totalCount = 0;
            var sources = new List<string>();
            if (File.Exists(baseFile)) sources.Add(baseFile);
            sources.AddRange(extras);

            var validSources = new List<string>();
            foreach (string src in sources)
            {
                try
                {
                    using (var fs = File.OpenRead(src))
                    {
                        if (fs.Length < 12) continue;
                        var hdr = new byte[12];
                        if (fs.Read(hdr, 0, 12) != 12) continue;
                        if (hdr[0] != expected[0] || hdr[1] != expected[1] || hdr[2] != expected[2] || hdr[3] != expected[3])
                            continue;
                        uint v = BitConverter.ToUInt32(hdr, 4);
                        uint c = BitConverter.ToUInt32(hdr, 8);
                        if (validSources.Count == 0) version = v;
                        else if (v != version) continue;
                        totalCount += c;
                        validSources.Add(src);
                    }
                }
                catch { }
            }

            if (validSources.Count == 0) return;
            Directory.CreateDirectory(Path.GetDirectoryName(outFile));
            using (var outFs = new FileStream(outFile, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
            {
                outFs.Write(expected, 0, 4);
                outFs.Write(BitConverter.GetBytes(version), 0, 4);
                outFs.Write(BitConverter.GetBytes(totalCount), 0, 4);
                var buf = new byte[1 << 20];
                foreach (string src in validSources)
                {
                    using (var inFs = File.OpenRead(src))
                    {
                        inFs.Seek(12, SeekOrigin.Begin);
                        int read;
                        while ((read = inFs.Read(buf, 0, buf.Length)) > 0)
                            outFs.Write(buf, 0, read);
                    }
                }
            }
        }

        internal static List<DiscoveredMap> DiscoverMaps(WorkshopMod[] resolved)
        {
            var result = new List<DiscoveredMap>();
            foreach (var mod in resolved)
            {
                var byName = new Dictionary<string, DiscoveredMap>(StringComparer.OrdinalIgnoreCase);
                var cellFilesByMap = new Dictionary<string, Dictionary<string, string>>(StringComparer.OrdinalIgnoreCase);
                var hasAnyInfo = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (string media in ModMediaRoots(mod))
                {
                    string mapsRoot = Path.Combine(media, "maps");
                    if (!Directory.Exists(mapsRoot)) continue;
                    foreach (string mapDir in Directory.GetDirectories(mapsRoot))
                    {
                        string dirName = Path.GetFileName(mapDir);
                        string infoPath = Path.Combine(mapDir, "map.info");
                        bool hasInfo = File.Exists(infoPath);
                        if (hasInfo) hasAnyInfo.Add(dirName);

                        // B42 mods frequently split map assets across common/media/maps/<Map> (cells)
                        // and 42/media/maps/<Map> (map.info, worldmap.xml, objects.lua, spawnpoints.lua)
                        // — sometimes with map.info only in 42/. Merge all layers unconditionally, then filter.
                        DiscoveredMap dm;
                        if (!byName.TryGetValue(dirName, out dm))
                        {
                            dm = new DiscoveredMap {
                                ModId = mod.Id,
                                MapDirName = dirName,
                                Folder = mapDir,
                                Title = dirName.Replace('_', ' '),
                                Description = "",
                                IsB42 = media.IndexOf("\\42\\", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                        (mod.ContentVersion != null && mod.ContentVersion.StartsWith("42", StringComparison.OrdinalIgnoreCase))
                            };
                            byName[dirName] = dm;
                            cellFilesByMap[dirName] = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                        }
                        else
                        {
                            dm.Folder = mapDir;
                            if (media.IndexOf("\\42\\", StringComparison.OrdinalIgnoreCase) >= 0)
                                dm.IsB42 = true;
                        }

                        if (hasInfo)
                            ParseMapInfo(infoPath, dm);
                        string descFile = Path.Combine(mapDir, "description.txt");
                        if (File.Exists(descFile))
                        {
                            try { dm.Description = File.ReadAllText(descFile, Encoding.UTF8).Trim(); } catch { }
                        }

                        var cellMap = cellFilesByMap[dirName];
                        foreach (string f in Directory.GetFiles(mapDir, "*", SearchOption.AllDirectories))
                        {
                            string fn = Path.GetFileName(f);
                            if (fn.EndsWith(".lotheader", StringComparison.OrdinalIgnoreCase) ||
                                fn.EndsWith(".lotpack", StringComparison.OrdinalIgnoreCase) ||
                                (fn.StartsWith("chunkdata_", StringComparison.OrdinalIgnoreCase) && fn.EndsWith(".bin", StringComparison.OrdinalIgnoreCase)))
                                cellMap[fn] = f;
                        }

                        string obj = Path.Combine(mapDir, "objects.lua");
                        if (File.Exists(obj)) dm.ObjectsLua = obj;
                        string sp = Path.Combine(mapDir, "spawnpoints.lua");
                        if (File.Exists(sp)) dm.SpawnPointsLua = sp;
                        string wm = Path.Combine(mapDir, "worldmap.xml");
                        if (File.Exists(wm)) dm.WorldMapXml = wm;
                        string wma = Path.Combine(mapDir, "worldmap-annotations.lua");
                        if (File.Exists(wma)) dm.WorldMapAnnotationsLua = wma;
                        string str = Path.Combine(mapDir, "streets.xml");
                        if (File.Exists(str)) dm.StreetsXml = str;
                        string wmf = Path.Combine(mapDir, "worldmap-forest.xml");
                        if (File.Exists(wmf)) dm.WorldMapForestXml = wmf;
                        string fpz = Path.Combine(mapDir, "forest.pyramid.zip");
                        if (File.Exists(fpz)) dm.ForestPyramidZip = fpz;
                        string bsm = Path.Combine(mapDir, "basements.lua");
                        if (File.Exists(bsm)) dm.BasementsLua = bsm;
                    }
                }
                foreach (var kv in byName)
                {
                    if (!hasAnyInfo.Contains(kv.Key) && cellFilesByMap[kv.Key].Count == 0)
                        continue;
                    kv.Value.CellFiles.Clear();
                    kv.Value.CellFiles.AddRange(cellFilesByMap[kv.Key].Values);
                    result.Add(kv.Value);
                }
            }
            return result;
        }

        private static void ParseMapInfo(string path, DiscoveredMap dm)
        {
            try
            {
                foreach (string raw in File.ReadAllLines(path, Encoding.UTF8))
                {
                    int eq = raw.IndexOf('=');
                    if (eq <= 0) continue;
                    string k = raw.Substring(0, eq).Trim();
                    string v = raw.Substring(eq + 1).Trim();
                    if (k.Equals("title", StringComparison.OrdinalIgnoreCase) && v.Length > 0)
                        dm.Title = v;
                    else if (k.Equals("description", StringComparison.OrdinalIgnoreCase) && v.Length > 0)
                        dm.Description = v;
                    else if (k.Equals("lots", StringComparison.OrdinalIgnoreCase) &&
                             v.IndexOf("Muldraugh, KY", StringComparison.OrdinalIgnoreCase) >= 0)
                        dm.HasVanillaLots = true;
                }
            }
            catch { }
        }

        private static bool RunPzrbakMapBake(string forkRoot, string pzrbak, string stockMedia,
            List<DiscoveredMap> maps, List<string> tileDefs, List<string> tileTextDefs, List<string> tilePacks,
            List<string> depthMaps, List<string> tileGeoms, List<string> tileDepthAssigns, List<string> spriteModels,
            bool standalone, string cacheRoot)
        {
            string stage = Path.Combine(Path.GetDirectoryName(cacheRoot), "stage-" + Path.GetFileName(cacheRoot));
            try
            {
                // Guard against filling the system drive during huge map bakes (e.g. 412x356 mega-maps).
                try
                {
                    string driveRoot = Path.GetPathRoot(Path.GetFullPath(cacheRoot));
                    if (!string.IsNullOrEmpty(driveRoot))
                    {
                        var drive = new DriveInfo(driveRoot);
                        int totalCellFiles = maps.Sum(m => m.CellFiles.Count);
                        long minFreeBytes = totalCellFiles > 1000 ? 12L * 1024 * 1024 * 1024 : 5L * 1024 * 1024 * 1024;
                        if (drive.AvailableFreeSpace < minFreeBytes)
                        {
                            Directory.CreateDirectory(cacheRoot);
                            File.WriteAllText(Path.Combine(cacheRoot, "pzrbak.log"),
                                "Aborted map bake: drive " + driveRoot + " has only " +
                                (drive.AvailableFreeSpace / (1024 * 1024 * 1024)) + " GB free (need at least " +
                                (minFreeBytes / (1024 * 1024 * 1024)) + " GB for " + totalCellFiles + " map files).\r\n",
                                new UTF8Encoding(false));
                            return false;
                        }
                    }
                }
                catch { }

                if (Directory.Exists(stage)) DeleteStaging(stage);
                Directory.CreateDirectory(stage);

                bool hasCustomTileDefs = tileDefs.Count > 0 || tileTextDefs.Count > 0;
                bool hasCustomTilePacks = tilePacks.Count > 0;
                bool hasCustomDepthMaps = depthMaps.Count > 0;

                // Junction every stock media subfolder except maps/ (and tile dirs when merging custom tiles).
                foreach (string sub in Directory.GetDirectories(stockMedia))
                {
                    string name = Path.GetFileName(sub);
                    if (name.Equals("maps", StringComparison.OrdinalIgnoreCase)) continue;
                    if (hasCustomTileDefs && name.Equals("tile_definitions", StringComparison.OrdinalIgnoreCase)) continue;
                    if (hasCustomTilePacks && name.Equals("texturepacks", StringComparison.OrdinalIgnoreCase)) continue;
                    if (hasCustomDepthMaps && name.Equals("depthmaps", StringComparison.OrdinalIgnoreCase)) continue;
                    CreateJunction(Path.Combine(stage, name), sub);
                }
                foreach (string f in Directory.GetFiles(stockMedia))
                {
                    string fn = Path.GetFileName(f);
                    if (tileGeoms.Count > 0 && fn.Equals("tileGeometry.txt", StringComparison.OrdinalIgnoreCase))
                        continue;
                    if ((tileDepthAssigns.Count > 0 || tileDefs.Count > 0 || tileTextDefs.Count > 0) &&
                        fn.Equals("tileDepthTextureAssignments.txt", StringComparison.OrdinalIgnoreCase))
                        continue;
                    if (spriteModels.Count > 0 && fn.Equals("spriteModels.txt", StringComparison.OrdinalIgnoreCase))
                        continue;
                    LinkOrCopy(f, Path.Combine(stage, fn));
                }
                if (tileGeoms.Count > 0)
                    MergeTilesetBlocks(Path.Combine(stockMedia, "tileGeometry.txt"), tileGeoms, Path.Combine(stage, "tileGeometry.txt"));
                if (tileDepthAssigns.Count > 0 || tileDefs.Count > 0 || tileTextDefs.Count > 0)
                    MergeTileDepthAssignments(Path.Combine(stockMedia, "tileDepthTextureAssignments.txt"), stockMedia, tileDepthAssigns, depthMaps, tileDefs, tileTextDefs, Path.Combine(stage, "tileDepthTextureAssignments.txt"));
                if (spriteModels.Count > 0)
                    MergeTilesetBlocks(Path.Combine(stockMedia, "spriteModels.txt"), spriteModels, Path.Combine(stage, "spriteModels.txt"));

                if (hasCustomTileDefs)
                {
                    string stockTd = Path.Combine(stockMedia, "tile_definitions");
                    string stageTd = Path.Combine(stage, "tile_definitions");
                    Directory.CreateDirectory(stageTd);
                    if (Directory.Exists(stockTd))
                    {
                        foreach (string f in Directory.GetFiles(stockTd))
                        {
                            string fn = Path.GetFileName(f);
                            if (!fn.Equals("newtiledefinitions.tiles", StringComparison.OrdinalIgnoreCase) &&
                                !fn.Equals("newtiledefinitions.tiles.txt", StringComparison.OrdinalIgnoreCase))
                                LinkOrCopy(f, Path.Combine(stageTd, fn));
                        }
                    }
                    // pzrbak reads newtiledefinitions.tiles.txt (text). Append mod *.tiles + *.tiles.txt sheets there
                    // and keep tiledefinitions_overlays.tiles untouched so stock building/overlay cutaways stay intact.
                    MergeChunkedBinary("tdef", Path.Combine(stockTd, "newtiledefinitions.tiles"), tileDefs,
                        Path.Combine(stageTd, "newtiledefinitions.tiles"));
                    MergeTileDefinitionsText(Path.Combine(stockTd, "newtiledefinitions.tiles.txt"), tileDefs, tileTextDefs,
                        Path.Combine(stageTd, "newtiledefinitions.tiles.txt"));
                }

                if (hasCustomTilePacks)
                {
                    string stockTp = Path.Combine(stockMedia, "texturepacks");
                    string stageTp = Path.Combine(stage, "texturepacks");
                    Directory.CreateDirectory(stageTp);
                    if (Directory.Exists(stockTp))
                    {
                        foreach (string f in Directory.GetFiles(stockTp))
                        {
                            string fn = Path.GetFileName(f);
                            if (!fn.Equals("Tiles2x.pack", StringComparison.OrdinalIgnoreCase))
                                LinkOrCopy(f, Path.Combine(stageTp, fn));
                        }
                    }
                    MergeTexturePacks(Path.Combine(stockTp, "Tiles2x.pack"), tilePacks,
                        Path.Combine(stageTp, "Tiles2x.pack"));
                }

                if (hasCustomDepthMaps)
                {
                    string stockDm = Path.Combine(stockMedia, "depthmaps");
                    string stageDm = Path.Combine(stage, "depthmaps");
                    Directory.CreateDirectory(stageDm);
                    if (Directory.Exists(stockDm))
                    {
                        foreach (string f in Directory.GetFiles(stockDm))
                            LinkOrCopy(f, Path.Combine(stageDm, Path.GetFileName(f)));
                    }
                    foreach (string f in depthMaps)
                        LinkOrCopy(f, Path.Combine(stageDm, Path.GetFileName(f)));
                }

                // Mirror stock maps/Muldraugh, KY with hardlinks and overlay checked map mod cells in load order.
                // In Standalone mode (e.g. Bryansk_Ultimate / Albacete KnoxMap), exclude all vanilla Kentucky cells,
                // worldmap XML/annotations/streets/forest, objects.lua, and basements.lua so vanilla never collides
                // and disk/RAM/VRAM footprint stays minimal.
                string stockMaps = Path.Combine(stockMedia, "maps");
                string stageMaps = Path.Combine(stage, "maps");
                Directory.CreateDirectory(stageMaps);
                if (Directory.Exists(stockMaps))
                {
                    foreach (string sub in Directory.GetDirectories(stockMaps))
                    {
                        string name = Path.GetFileName(sub);
                        if (name.Equals("Muldraugh, KY", StringComparison.OrdinalIgnoreCase))
                        {
                            string target = Path.Combine(stageMaps, name);
                            Directory.CreateDirectory(target);
                            if (standalone)
                            {
                                foreach (string keep in new[] { "map.info", "WorldGenOverride.lua", "regions.lua", "spawnpoints.lua", "basements.lua" })
                                {
                                    string srcFile = Path.Combine(sub, keep);
                                    if (File.Exists(srcFile))
                                        LinkOrCopy(srcFile, Path.Combine(target, keep));
                                }
                            }
                            else
                            {
                                foreach (string f in Directory.GetFiles(sub))
                                    LinkOrCopy(f, Path.Combine(target, Path.GetFileName(f)));
                            }
                            foreach (string d in Directory.GetDirectories(sub))
                                CreateJunction(Path.Combine(target, Path.GetFileName(d)), d);
                        }
                        else
                        {
                            CreateJunction(Path.Combine(stageMaps, name), sub);
                        }
                    }
                }

                string muldraugh = Path.Combine(stageMaps, "Muldraugh, KY");
                Directory.CreateDirectory(muldraugh);
                string stockMuldraugh = Path.Combine(stockMedia, "maps", "Muldraugh, KY");
                if (standalone)
                {
                    // Seed minimal valid files so pzrbak never inherits vanilla Kentucky zones,
                    // town labels ("LOUISVILLE", "WEST POINT"), forest polygons, or street lines.
                    // Stock basements.lua (templates) and forest.pyramid.zip are kept via hardlink above so
                    // pzrbak's basement and worldmap domains always succeed with 0 vanilla placements.
                    File.WriteAllText(Path.Combine(muldraugh, "objects.lua"), "objects = {\n}\n", new UTF8Encoding(false));
                    File.WriteAllText(Path.Combine(muldraugh, "worldmap-annotations.lua"), "-- standalone map\n", new UTF8Encoding(false));
                    File.WriteAllText(Path.Combine(muldraugh, "streets.xml"), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<streets version=\"1.0\">\n</streets>\n", new UTF8Encoding(false));
                    File.WriteAllText(Path.Combine(muldraugh, "worldmap.xml"), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<world version=\"1.0\">\n</world>\n", new UTF8Encoding(false));
                    File.WriteAllText(Path.Combine(muldraugh, "worldmap-forest.xml"), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<world version=\"1.0\">\n</world>\n", new UTF8Encoding(false));
                    // Write a valid empty ZIP archive for forest.pyramid.zip so vanilla Kentucky's forest silhouette
                    // never bleeds onto standalone maps on the world map.
                    File.WriteAllBytes(Path.Combine(muldraugh, "forest.pyramid.zip"),
                        new byte[] { 0x50, 0x4B, 0x05, 0x06, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 });

                    foreach (var dm in maps)
                    {
                        if (!string.IsNullOrEmpty(dm.WorldMapAnnotationsLua) && File.Exists(dm.WorldMapAnnotationsLua))
                            WriteMapText(Path.Combine(muldraugh, "worldmap-annotations.lua"),
                                RawUtf8LuaEscapes(ReadMapText(dm.WorldMapAnnotationsLua)));
                        if (!string.IsNullOrEmpty(dm.StreetsXml) && File.Exists(dm.StreetsXml))
                            WriteMapText(Path.Combine(muldraugh, "streets.xml"), ReadMapText(dm.StreetsXml));
                        if (!string.IsNullOrEmpty(dm.WorldMapForestXml) && File.Exists(dm.WorldMapForestXml))
                            WriteMapText(Path.Combine(muldraugh, "worldmap-forest.xml"), ReadMapText(dm.WorldMapForestXml));
                        if (!string.IsNullOrEmpty(dm.ForestPyramidZip) && File.Exists(dm.ForestPyramidZip))
                            LinkOrCopy(dm.ForestPyramidZip, Path.Combine(muldraugh, "forest.pyramid.zip"));
                        if (!string.IsNullOrEmpty(dm.BasementsLua) && File.Exists(dm.BasementsLua))
                            LinkOrCopy(dm.BasementsLua, Path.Combine(muldraugh, "basements.lua"));
                    }
                }
                StageAndMergeCells(stockMuldraugh, muldraugh, maps, standalone, cacheRoot);
                MergeWorldMapXml(Path.Combine(muldraugh, "worldmap.xml"), maps);
                MergeObjectsLua(Path.Combine(muldraugh, "objects.lua"), maps);
                EnsureWaterFlow(Path.Combine(muldraugh, "objects.lua"), muldraugh);

                Directory.CreateDirectory(cacheRoot);
                string pzreDir = Path.Combine(forkRoot, "pzre");
                string bakeLogPath = Path.Combine(cacheRoot, "pzrbak.log");
                int bakeCellFiles = maps.Sum(m => m.CellFiles.Count);
                // Estimate unique cell count (~2 files per cell: .lotheader + .lotpack) for live town progress/ETA.
                int estimatedCells = Math.Max(1, Directory.GetFiles(muldraugh, "*.lotheader").Length);
                // RAM-aware thread cap: balances bake speed on high-RAM machines (32-64+ GB)
                // while preventing virtual memory / pagefile spikes on 8-16 GB systems.
                long ramGb = GetTotalRamGb();
                string threadArg;
                if (bakeCellFiles > 50000)
                    threadArg = ramGb >= 48 ? " -threads:4" : (ramGb >= 24 ? " -threads:2" : " -threads:1");
                else if (bakeCellFiles > 5000)
                    threadArg = ramGb >= 24 ? " -threads:4" : (ramGb >= 16 ? " -threads:2" : " -threads:1");
                else if (bakeCellFiles > 1000)
                    threadArg = ramGb >= 16 ? " -threads:4" : " -threads:2";
                else
                    threadArg = "";

                if (bakeCellFiles > 500)
                {
                    // Incremental, checkpointed 5-stage bake for large maps:
                    // Each stage runs in its own pzrbak.exe process so Windows immediately reclaims
                    // 100% of RAM/pagefile between stages, and completed stages are skipped on resume.
                    // Timeout is an inactivity/stall timeout (not a hard wall-clock kill), so actively
                    // progressing mega-maps (e.g. 200k+ cells) are never aborted mid-bake.
                    var stages = new[]
                    {
                        new { Name = "town", Label = "Map tiles & cells", Args = "-domain:town" + threadArg, Timeout = 1200000, BestEffort = false, StartFrac = 0.08, EndFrac = 0.58, TrackCells = true },
                        new { Name = "core", Label = "Worldgen & trees", Args = "-domain:sprite_model,worldgen,tree_bands -skip:town", Timeout = 1200000, BestEffort = false, StartFrac = 0.58, EndFrac = 0.66, TrackCells = false },
                        new { Name = "world", Label = "Basements & worldmap", Args = "-domain:basement,worldmap -skip:town", Timeout = 1800000, BestEffort = false, StartFrac = 0.66, EndFrac = 0.78, TrackCells = false },
                        new { Name = "nav", Label = "Zombie pathfinding", Args = "-domain:zombie_nav -skip:town" + threadArg, Timeout = 1800000, BestEffort = false, StartFrac = 0.78, EndFrac = 0.90, TrackCells = false },
                        new { Name = "bc7", Label = "BC7 texture atlas", Args = "-domain:town_bc7 -skip:town" + threadArg, Timeout = 1800000, BestEffort = true, StartFrac = 0.90, EndFrac = 0.99, TrackCells = false }
                    };
                    var logHeader = "=== STAGED BAKE (cells=" + bakeCellFiles + ", standalone=" + standalone + ", threads='" + threadArg.Trim() + "') ===\r\n";
                    try { File.AppendAllText(bakeLogPath, logHeader, new UTF8Encoding(false)); } catch { }
                    for (int si = 0; si < stages.Length; si++)
                    {
                        var st = stages[si];
                        string stageTag = "Map [" + (si + 1) + "/" + stages.Length + ": " + st.Label + "]";
                        string marker = Path.Combine(cacheRoot, ".stage-" + st.Name + ".done");
                        if (File.Exists(marker))
                        {
                            try { File.AppendAllText(bakeLogPath, "=== STAGE " + (si + 1) + "/" + stages.Length + " " + st.Name + " (resumed: already done) ===\r\n", new UTF8Encoding(false)); } catch { }
                            BakeProgress.Report(stageTag + " — already baked, skipping...", st.EndFrac);
                            continue;
                        }
                        BakeProgress.Report("Baking " + stageTag + "...", st.StartFrac);
                        string stageLog;
                        bool stOk = RunPzrbakCommand(forkRoot, pzrbak,
                            "bake -media:\"" + stage + "\" -pzre:\"" + pzreDir + "\" -out:\"" + cacheRoot +
                            "\" " + st.Args + " -yes -progress:lines",
                            st.Timeout, out stageLog,
                            stageTag, cacheRoot, st.TrackCells ? estimatedCells : 0, st.StartFrac, st.EndFrac);
                        try { File.AppendAllText(bakeLogPath, "=== STAGE " + (si + 1) + "/" + stages.Length + " " + st.Name + " (ok=" + stOk + ") ===\r\n" + stageLog + "\r\n", new UTF8Encoding(false)); } catch { }
                        if (stOk)
                        {
                            try { File.WriteAllText(marker, DateTime.UtcNow.ToString("O")); } catch { }
                            BakeProgress.Report(stageTag + " — done", st.EndFrac);
                        }
                        else if (!st.BestEffort)
                        {
                            return false;
                        }
                    }
                    return true;
                }

                // Small/medium maps (<= 500 cell files): fast 2-pass bake.
                BakeProgress.Report("Baking map [1/2: world & tiles]...", 0.12);
                string pass1Log;
                bool ok = RunPzrbakCommand(forkRoot, pzrbak,
                    "bake -media:\"" + stage + "\" -pzre:\"" + pzreDir + "\" -out:\"" + cacheRoot +
                    "\" -domain:town,basement,worldmap,worldgen,tree_bands,zombie_nav,sprite_model" + threadArg + " -yes -progress:lines",
                    900000, out pass1Log,
                    "Map [1/2: world & tiles]", cacheRoot, estimatedCells, 0.12, 0.80);
                try { File.WriteAllText(bakeLogPath, "=== PASS 1 (ok=" + ok + ", standalone=" + standalone + ") ===\r\n" + pass1Log + "\r\n", new UTF8Encoding(false)); } catch { }
                if (!ok) return false;

                // Pass 2 (best-effort): BC7-compressed tile atlas. Some mod packs have >1024px pages that
                // pzrbak's town_bc7 rejects; if this pass fails, pz.exe cleanly falls back to baked pages.twpg.cbor.
                BakeProgress.Report("Baking map [2/2: BC7 texture atlas]...", 0.82);
                string pass2Log;
                bool ok2 = RunPzrbakCommand(forkRoot, pzrbak,
                    "bake -media:\"" + stage + "\" -pzre:\"" + pzreDir + "\" -out:\"" + cacheRoot +
                    "\" -domain:town_bc7 -skip:town" + threadArg + " -yes -progress:lines",
                    600000, out pass2Log,
                    "Map [2/2: BC7 atlas]", cacheRoot, 0, 0.82, 0.98);
                try { File.AppendAllText(bakeLogPath, "=== PASS 2 town_bc7 (ok=" + ok2 + ") ===\r\n" + pass2Log + "\r\n", new UTF8Encoding(false)); } catch { }
                return true;
            }
            catch
            {
                return false;
            }
            finally
            {
                try { if (Directory.Exists(stage)) DeleteStaging(stage); } catch { }
            }
        }

        private static bool RunPzrbakCommand(string forkRoot, string pzrbak, string arguments, int timeoutMs, out string combinedLog,
            string progressLabel = null, string cacheRoot = null, int expectedCells = 0, double startFrac = 0.0, double endFrac = 1.0)
        {
            combinedLog = "";
            var psi = new ProcessStartInfo(pzrbak) {
                Arguments = arguments,
                WorkingDirectory = forkRoot,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true
            };
            var stdoutBuf = new StringBuilder();
            var stderrBuf = new StringBuilder();
            string lastLine = "";
            var sync = new object();
            long lastActivityTicks = DateTime.UtcNow.Ticks;
            bool timedOut = false;
            using (var proc = Process.Start(psi))
            {
                if (proc == null) return false;
                proc.OutputDataReceived += (s, e) =>
                {
                    if (e.Data == null) return;
                    System.Threading.Interlocked.Exchange(ref lastActivityTicks, DateTime.UtcNow.Ticks);
                    lock (sync)
                    {
                        stdoutBuf.AppendLine(e.Data);
                        string trimmed = e.Data.Trim();
                        if (trimmed.Length > 0)
                            lastLine = trimmed.Replace('\t', ' ');
                    }
                };
                proc.ErrorDataReceived += (s, e) =>
                {
                    if (e.Data == null) return;
                    System.Threading.Interlocked.Exchange(ref lastActivityTicks, DateTime.UtcNow.Ticks);
                    lock (sync) { stderrBuf.AppendLine(e.Data); }
                };
                proc.BeginOutputReadLine();
                proc.BeginErrorReadLine();

                var sw = Stopwatch.StartNew();
                string stageTownDir = string.IsNullOrEmpty(cacheRoot) ? null : Path.Combine(cacheRoot + ".stage", "town");
                string outTownDir = string.IsNullOrEmpty(cacheRoot) ? null : Path.Combine(cacheRoot, "town");
                DateTime lastCellScan = DateTime.MinValue;
                int cellScanIntervalMs = expectedCells > 5000 ? 5000 : 1500;
                int bakedCells = 0;
                int stallLimitMs = Math.Max(600000, timeoutMs);
                const long AbsoluteMaxMs = 43200000L; // 12h absolute safety cap

                while (!proc.WaitForExit(500))
                {
                    if (expectedCells > 0 && (DateTime.UtcNow - lastCellScan).TotalMilliseconds >= cellScanIntervalMs)
                    {
                        lastCellScan = DateTime.UtcNow;
                        try
                        {
                            string dir = (stageTownDir != null && Directory.Exists(stageTownDir)) ? stageTownDir
                                : (outTownDir != null && Directory.Exists(outTownDir)) ? outTownDir : null;
                            if (dir != null)
                            {
                                int count = Directory.EnumerateFiles(dir, "c_*.twk4.cbor").Count();
                                if (count != bakedCells)
                                {
                                    bakedCells = count;
                                    System.Threading.Interlocked.Exchange(ref lastActivityTicks, DateTime.UtcNow.Ticks);
                                }
                            }
                        }
                        catch { }
                    }
                    long idleMs = (DateTime.UtcNow.Ticks - System.Threading.Interlocked.Read(ref lastActivityTicks)) / TimeSpan.TicksPerMillisecond;
                    if (idleMs > stallLimitMs || sw.ElapsedMilliseconds > AbsoluteMaxMs)
                    {
                        timedOut = true;
                        try { proc.Kill(); } catch { }
                        break;
                    }
                    if (!string.IsNullOrEmpty(progressLabel))
                    {
                        double? frac = null;
                        string detail = null;
                        if (expectedCells > 0 && bakedCells > 0)
                        {
                            double sub = Math.Min(0.99, (double)bakedCells / expectedCells);
                            frac = startFrac + (endFrac - startFrac) * sub;
                            string etaText = "";
                            if (sub >= 0.02 && sw.Elapsed.TotalSeconds >= 3)
                            {
                                double remainingSec = sw.Elapsed.TotalSeconds * (1.0 - sub) / sub;
                                if (remainingSec > 1 && remainingSec < 86400)
                                    etaText = " · ~" + BakeProgress.FormatDuration(TimeSpan.FromSeconds(remainingSec)) + " left";
                            }
                            detail = string.Format(CultureInfo.InvariantCulture,
                                "{0} — {1:0}% ({2:N0}/{3:N0} cells) · {4}{5}",
                                progressLabel, sub * 100.0, bakedCells, expectedCells,
                                BakeProgress.FormatDuration(sw.Elapsed), etaText);
                        }
                        else
                        {
                            string lineCopy;
                            lock (sync) { lineCopy = lastLine; }
                            if (lineCopy.Length > 48) lineCopy = lineCopy.Substring(0, 48) + "...";
                            frac = startFrac + (endFrac - startFrac) * Math.Min(0.85, sw.Elapsed.TotalSeconds / 60.0);
                            detail = progressLabel + " · " + BakeProgress.FormatDuration(sw.Elapsed) +
                                (lineCopy.Length > 0 ? " (" + lineCopy + ")" : "");
                        }
                        BakeProgress.Report(detail, frac);
                    }
                }
                proc.WaitForExit();
                string stdout, stderr;
                lock (sync)
                {
                    stdout = stdoutBuf.ToString();
                    stderr = stderrBuf.ToString();
                }
                combinedLog = "exit=" + (timedOut ? "STALL_TIMEOUT" : (proc.HasExited ? proc.ExitCode.ToString() : "UNKNOWN")) +
                    "\r\n--- stdout ---\r\n" + stdout + "\r\n--- stderr ---\r\n" + stderr;
                return !timedOut && proc.HasExited && proc.ExitCode == 0;
            }
        }

        private static int MergeSpawns(string baseSpawnsPath, string outSpawnsPath, List<DiscoveredMap> maps, bool standalone)
        {
            string baseText = File.ReadAllText(baseSpawnsPath, Encoding.UTF8);
            bool hasModSpawns = maps.Any(m => !string.IsNullOrEmpty(m.SpawnPointsLua) && File.Exists(m.SpawnPointsLua) &&
                ParseSpawnPointsLua(m.SpawnPointsLua, m.IsB42 ? 256 : 300).Count > 0);
            string headerLine = "# the map's spawn regions (pzrbak's town domain): region DIR, title, desc, point TABLE X Y Z, profession NAME TABLES\n";
            if (baseText.StartsWith("#", StringComparison.Ordinal))
            {
                int nl = baseText.IndexOf('\n');
                headerLine = nl >= 0 ? baseText.Substring(0, nl + 1) : baseText + "\n";
            }
            string existing = (standalone && hasModSpawns) ? headerLine : baseText;
            var existingRegions = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (Match m in Regex.Matches(existing, @"(?m)^region\s+(\S+)"))
                existingRegions.Add(m.Groups[1].Value.Trim());

            var sb = new StringBuilder(existing);
            if (existing.Length > 0 && !existing.EndsWith("\n", StringComparison.Ordinal))
                sb.AppendLine();

            int added = 0;
            foreach (var dm in maps)
            {
                if (string.IsNullOrEmpty(dm.SpawnPointsLua) || !File.Exists(dm.SpawnPointsLua))
                    continue;
                string regionId = Regex.Replace(dm.MapDirName.Trim(), @"\s+", "_");
                if (existingRegions.Contains(regionId))
                    continue;
                var points = ParseSpawnPointsLua(dm.SpawnPointsLua, dm.IsB42 ? 256 : 300);
                if (points.Count == 0)
                    continue;

                existingRegions.Add(regionId);
                sb.AppendLine("region " + regionId);
                sb.AppendLine("title " + CleanLine(dm.Title));
                string desc = string.IsNullOrWhiteSpace(dm.Description)
                    ? dm.Title + "|Custom Workshop map loaded via PZ:RE Workshop Bridge."
                    : CleanLine(dm.Description.Replace("\r\n", "|").Replace("\n", "|"));
                sb.AppendLine("desc " + desc);

                var byProf = points.GroupBy(p => p.Profession, StringComparer.OrdinalIgnoreCase).ToList();
                foreach (var grp in byProf)
                {
                    string table = CleanToken(grp.Key);
                    foreach (var pt in grp)
                        sb.AppendLine("point " + table + " " + pt.X + " " + pt.Y + " " + pt.Z);
                }
                foreach (var grp in byProf)
                {
                    string table = CleanToken(grp.Key);
                    sb.AppendLine("profession " + table + " " + table);
                }
                added++;
            }

            File.WriteAllText(outSpawnsPath, sb.ToString(), new UTF8Encoding(false));
            return added;
        }

        private static List<SpawnPoint> ParseSpawnPointsLua(string path, int cellSize)
        {
            var points = new List<SpawnPoint>();
            string text;
            try { text = File.ReadAllText(path, Encoding.UTF8); }
            catch { return points; }

            // Match profession blocks: unemployed = { { worldX = ..., worldY = ..., posX = ..., posY = ..., posZ = ... }, ... }
            var profMatches = Regex.Matches(text, @"([A-Za-z0-9_]+)\s*=\s*\{([\s\S]*?)\n\s*\}", RegexOptions.Multiline);
            foreach (Match pm in profMatches)
            {
                string prof = pm.Groups[1].Value.Trim();
                string body = pm.Groups[2].Value;
                var ptMatches = Regex.Matches(body, @"\{([^{}]+)\}");
                foreach (Match ptm in ptMatches)
                {
                    string inner = ptm.Groups[1].Value;
                    int wx = 0, wy = 0, px, py, pz = 0;
                    if (TryInt(inner, "posX", out px) && TryInt(inner, "posY", out py))
                    {
                        TryInt(inner, "worldX", out wx);
                        TryInt(inner, "worldY", out wy);
                        TryInt(inner, "posZ", out pz);
                        points.Add(new SpawnPoint {
                            Profession = prof,
                            X = wx * cellSize + px,
                            Y = wy * cellSize + py,
                            Z = pz
                        });
                    }
                }
            }
            return points;
        }

        private static bool TryInt(string block, string field, out int value)
        {
            value = 0;
            var m = Regex.Match(block, @"\b" + field + @"\s*=\s*(-?\d+)", RegexOptions.IgnoreCase);
            return m.Success && int.TryParse(m.Groups[1].Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out value);
        }

        private static string CleanLine(string s) { return (s ?? "").Replace('\r', ' ').Replace('\n', ' ').Trim(); }
        private static string CleanToken(string s) { return Regex.Replace((s ?? "unemployed").Trim(), @"[^A-Za-z0-9_]", ""); }

        // Raise this whenever the staged inputs or pzrbak arguments change, so existing bakes are redone.
        // 2: one still WaterFlow for maps without any, raw UTF-8 annotation text, no wall depth preset on roofs.
        private const int StagingRecipe = 2;

        private static string ComputeCacheKey(string pzrbak, string forkRoot, List<DiscoveredMap> maps,
            List<string> tileDefs, List<string> tileTextDefs, List<string> tilePacks,
            List<string> depthMaps, List<string> tileGeoms, List<string> tileDepthAssigns, List<string> spriteModels,
            bool standalone)
        {
            var sb = new StringBuilder();
            // The key used to cover only the inputs, so a change to how they are staged left every
            // existing bake in place: 0.36.6.5, 0.36.6.7 and 0.36.6.8 all reused one bake of the same map.
            sb.Append("recipe=").Append(StagingRecipe).Append('\n');
            bool hasCustomTiles = (tileDefs != null && tileDefs.Count > 0) || (tileTextDefs != null && tileTextDefs.Count > 0);
            sb.Append(hasCustomTiles ? "mapbake-v15|" : (standalone ? "mapbake-v14|" : "mapbake-v13|"))
              .Append(standalone ? "standalone=1\n" : "standalone=0\n");
            if (File.Exists(pzrbak))
            {
                var fi = new FileInfo(pzrbak);
                sb.Append(fi.Length).Append(':').Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
            }
            foreach (var dm in maps)
            {
                sb.Append(dm.ModId).Append('|').Append(dm.MapDirName).Append('|').Append(dm.CellFiles.Count).Append('\n');
                foreach (string f in dm.CellFiles.OrderBy(x => x, StringComparer.OrdinalIgnoreCase))
                {
                    var fi = new FileInfo(f);
                    sb.Append(Path.GetFileName(f)).Append(':').Append(fi.Length).Append(':').Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
                }
                if (!string.IsNullOrEmpty(dm.SpawnPointsLua) && File.Exists(dm.SpawnPointsLua))
                {
                    var fi = new FileInfo(dm.SpawnPointsLua);
                    sb.Append("spawns:").Append(fi.Length).Append(':').Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
                }
            }
            foreach (string f in tileDefs.Concat(tileTextDefs).Concat(tilePacks).Concat(depthMaps)
                .Concat(tileGeoms).Concat(tileDepthAssigns).Concat(spriteModels))
            {
                var fi = new FileInfo(f);
                sb.Append("tile:").Append(Path.GetFileName(f)).Append(':').Append(fi.Length).Append(':').Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
            }
            var policies = CellMerger.LoadPolicies();
            foreach (var kv in policies.OrderBy(x => x.Key, StringComparer.OrdinalIgnoreCase))
            {
                if (kv.Value != null && kv.Value.Mode != CellMerger.OverlapMode.AutoMerge)
                    sb.Append("overlap:").Append(kv.Key).Append('=').Append(kv.Value.Mode).Append(':').Append(kv.Value.PreferredMod).Append('\n');
            }
            using (var sha = SHA256.Create())
            {
                byte[] hash = sha.ComputeHash(Encoding.UTF8.GetBytes(sb.ToString()));
                return BitConverter.ToString(hash).Replace("-", "").ToLowerInvariant().Substring(0, 16);
            }
        }

        private static void LinkOrCopy(string src, string dst)
        {
            if (File.Exists(dst)) File.Delete(dst);
            if (!CreateHardLink(dst, src, IntPtr.Zero))
                File.Copy(src, dst, true);
        }

        private static void CreateJunction(string linkDir, string targetDir)
        {
            var psi = new ProcessStartInfo("cmd.exe", "/c mklink /J \"" + linkDir + "\" \"" + targetDir + "\"") {
                UseShellExecute = false, CreateNoWindow = true
            };
            using (var p = Process.Start(psi))
                if (p != null) p.WaitForExit(10000);
        }

        private static void PruneOldMapCaches(string mapsCacheDir, string keepKey)
        {
            if (!Directory.Exists(mapsCacheDir)) return;
            foreach (string dir in Directory.GetDirectories(mapsCacheDir))
            {
                string name = Path.GetFileName(dir);
                if (!string.IsNullOrEmpty(keepKey) && name.Equals(keepKey, StringComparison.OrdinalIgnoreCase))
                    continue;
                try { DeleteStaging(dir); }
                catch { }
            }
        }

        private static void DeleteStaging(string stage)
        {
            // Remove junctions safely without deleting target contents.
            foreach (string dir in Directory.GetDirectories(stage, "*", SearchOption.AllDirectories).OrderByDescending(d => d.Length))
            {
                var attr = File.GetAttributes(dir);
                if ((attr & FileAttributes.ReparsePoint) != 0)
                    Directory.Delete(dir, false);
            }
            Directory.Delete(stage, true);
        }

        private static string RelativePath(string baseDir, string fullPath)
        {
            string b = baseDir.TrimEnd('\\', '/') + "\\";
            if (!fullPath.StartsWith(b, StringComparison.OrdinalIgnoreCase)) return null;
            return fullPath.Substring(b.Length).Replace('\\', '/');
        }

        private static string ReadMapText(string path)
        {
            byte[] bytes = File.ReadAllBytes(path);
            int start = 0;
            if (bytes.Length >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
                start = 3;
            try
            {
                return new UTF8Encoding(false, true).GetString(bytes, start, bytes.Length - start);
            }
            catch (DecoderFallbackException)
            {
                // Russian map packs commonly store annotations and streets as Windows-1251.
                return Encoding.GetEncoding(1251).GetString(bytes, start, bytes.Length - start);
            }
        }

        private static void WriteMapText(string path, string text)
        {
            if (File.Exists(path)) File.Delete(path);
            File.WriteAllText(path, text ?? "", new UTF8Encoding(false));
        }

        // pz.exe draws no water at all while data/town/water.twwf.cbor holds zero flows (measured on
        // 1b6561cfb: a lake is black with 0 flows and draws with a single flow 2,800 tiles away).
        // Generated maps ship water tiles without any WaterFlow object. The stock game treats that as
        // still water, and stock lakes are marked the same way (WaterSpeed = 0), so add one still flow.
        private static void EnsureWaterFlow(string objectsPath, string stagedMapFolder)
        {
            if (!File.Exists(objectsPath)) return;
            string objects = ReadMapText(objectsPath);
            if (Regex.IsMatch(objects, @"type\s*=\s*""WaterFlow"""))
                return;
            int close = objects.LastIndexOf('}');
            if (close < 0) return;

            int cellX = int.MaxValue, cellY = int.MaxValue;
            foreach (string header in Directory.GetFiles(stagedMapFolder, "*.lotheader"))
            {
                string[] parts = Path.GetFileNameWithoutExtension(header).Split('_');
                int x, y;
                if (parts.Length != 2 || !int.TryParse(parts[0], NumberStyles.Integer, CultureInfo.InvariantCulture, out x) ||
                    !int.TryParse(parts[1], NumberStyles.Integer, CultureInfo.InvariantCulture, out y))
                    continue;
                if (y < cellY || (y == cellY && x < cellX)) { cellX = x; cellY = y; }
            }
            if (cellX == int.MaxValue) return;

            string flow = "  { name = \"\", type = \"WaterFlow\", x = " +
                (cellX * 256 + 128).ToString(CultureInfo.InvariantCulture) + ", y = " +
                (cellY * 256 + 128).ToString(CultureInfo.InvariantCulture) +
                ", z = 0, width = 1, height = 1, properties = { WaterDirection = 0, WaterSpeed = 0 } },\n";
            int prev = close - 1;
            while (prev >= 0 && char.IsWhiteSpace(objects[prev])) prev--;
            string sep = (prev >= 0 && objects[prev] != ',' && objects[prev] != '{') ? ",\n" : "\n";
            WriteMapText(objectsPath, objects.Insert(close, sep + flow));
        }

        // Map generators write non-ASCII label text as decimal byte escapes ("Jos\195\169"). pzrbak's
        // Lua turns every escaped byte into its own character, so the baked place name reads "JosÃ©",
        // while the same bytes written raw in the file bake correctly. Rewrite each run of escaped bytes
        // that is a complete UTF-8 sequence as the character itself; every other escape is left as it is.
        internal static string RawUtf8LuaEscapes(string lua)
        {
            if (string.IsNullOrEmpty(lua) || lua.IndexOf('\\') < 0) return lua;
            var output = new StringBuilder(lua.Length);
            var run = new List<byte>();
            var runText = new StringBuilder();
            var strict = new UTF8Encoding(false, true);
            Action flush = () =>
            {
                if (run.Count == 0) return;
                string decoded = null;
                try { decoded = strict.GetString(run.ToArray()); }
                catch (DecoderFallbackException) { }
                output.Append(decoded ?? runText.ToString());
                run.Clear();
                runText.Clear();
            };
            int i = 0;
            while (i < lua.Length)
            {
                char c = lua[i];
                if (c != '\\' || i + 1 >= lua.Length)
                {
                    flush();
                    output.Append(c);
                    i++;
                    continue;
                }
                int digits = 0, value = 0;
                while (digits < 3 && i + 1 + digits < lua.Length && lua[i + 1 + digits] >= '0' && lua[i + 1 + digits] <= '9')
                {
                    value = value * 10 + (lua[i + 1 + digits] - '0');
                    digits++;
                }
                if (digits > 0 && value >= 0x80 && value <= 0xFF)
                {
                    run.Add((byte)value);
                    runText.Append(lua, i, 1 + digits);
                    i += 1 + digits;
                    continue;
                }
                // Any other escape (\n, \", \\, \65 ...) passes through whole, so "\\195" stays a backslash and digits.
                flush();
                int length = digits > 0 ? 1 + digits : 2;
                output.Append(lua, i, length);
                i += length;
            }
            flush();
            return output.ToString();
        }
    }
}
