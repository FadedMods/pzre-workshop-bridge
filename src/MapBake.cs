using System;
using System.Collections.Generic;
using System.Diagnostics;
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

        private sealed class DiscoveredMap
        {
            internal string ModId;
            internal string MapDirName;
            internal string Folder;
            internal string Title;
            internal string Description;
            internal bool IsB42;
            internal List<string> CellFiles = new List<string>();
            internal string ObjectsLua;
            internal string SpawnPointsLua;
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
            var maps = DiscoverMaps(resolved);
            if (maps.Count == 0)
                return rows;

            var tileDefs = DiscoverModTileFiles(resolved, "*.tiles", true);
            var tilePacks = DiscoverModTilePacks(resolved);
            var depthMaps = DiscoverModDepthMaps(resolved);

            string pzrbak = Path.Combine(forkRoot, "pzrbak.exe");
            string stockMedia = catalog.StockFolders()
                .Select(f => Path.Combine(f, "media"))
                .FirstOrDefault(Directory.Exists);

            string cacheKey = ComputeCacheKey(pzrbak, forkRoot, maps, tileDefs, tilePacks);
            string cacheRoot = Path.Combine(runtimeFolder, "baked", "maps", cacheKey);
            string doneStamp = Path.Combine(cacheRoot, ".done");
            bool hasCells = maps.Any(m => m.CellFiles.Count > 0);
            bool bakedCells = false;

            if (hasCells && File.Exists(pzrbak) && stockMedia != null)
            {
                if (!File.Exists(doneStamp))
                {
                    bakedCells = RunPzrbakMapBake(forkRoot, pzrbak, stockMedia, maps, tileDefs, tilePacks, depthMaps, cacheRoot);
                    if (bakedCells)
                        File.WriteAllText(doneStamp, "ok\r\n", new UTF8Encoding(false));
                }
                else
                {
                    bakedCells = true;
                }
            }

            // Always merge mod map spawn regions into data/town/spawns.txt so maps appear in Solo -> New Game.
            string baseSpawns = Path.Combine(cacheRoot, "town", "spawns.txt");
            if (!File.Exists(baseSpawns))
                baseSpawns = Path.Combine(forkRoot, "data", "town", "spawns.txt");
            int addedRegions = 0;
            if (File.Exists(baseSpawns))
            {
                string outSpawns = Path.Combine(cacheRoot, "town", "spawns.txt");
                Directory.CreateDirectory(Path.GetDirectoryName(outSpawns));
                addedRegions = MergeSpawns(baseSpawns, outSpawns, maps);
            }

            // Emit asset redirects for all baked town/ and worldmap/ files (including merged spawns.txt).
            foreach (string domain in new[] { "town", "worldmap" })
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

            var parts = new List<string>();
            if (bakedCells)
                parts.Add(maps.Count + " map mod(s) baked");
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
                foreach (string media in ModMediaRoots(mod))
                {
                    var dirs = new List<string> { media };
                    if (includeTileDefsSubdir)
                    {
                        string td = Path.Combine(media, "tile_definitions");
                        if (Directory.Exists(td)) dirs.Add(td);
                    }
                    foreach (string d in dirs)
                    {
                        foreach (string f in Directory.GetFiles(d, pattern))
                        {
                            string key = mod.Id + "|" + Path.GetFileName(f);
                            if (!byKey.ContainsKey(key)) order.Add(key);
                            byKey[key] = f;
                        }
                    }
                }
            }
            return order.Select(k => byKey[k]).ToList();
        }

        private static List<string> DiscoverModTilePacks(WorkshopMod[] resolved)
        {
            var result = new List<string>();
            foreach (var mod in resolved)
            {
                var modPacks = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                foreach (string media in ModMediaRoots(mod))
                {
                    string tp = Path.Combine(media, "texturepacks");
                    if (!Directory.Exists(tp)) continue;
                    foreach (string f in Directory.GetFiles(tp, "*.pack"))
                    {
                        string fn = Path.GetFileName(f);
                        if (fn.StartsWith("UI", StringComparison.OrdinalIgnoreCase) ||
                            fn.StartsWith("RadioIcons", StringComparison.OrdinalIgnoreCase) ||
                            fn.StartsWith("WeatherFx", StringComparison.OrdinalIgnoreCase))
                            continue;
                        modPacks[fn] = f;
                    }
                }
                // If a mod provides both foo.pack (1x) and foo2x.pack (2x), keep only the 2x pack.
                foreach (var kv in modPacks)
                {
                    string stem = Path.GetFileNameWithoutExtension(kv.Key);
                    if (!stem.EndsWith("2x", StringComparison.OrdinalIgnoreCase) &&
                        (modPacks.ContainsKey(stem + "2x.pack") || modPacks.ContainsKey(stem + "_2x.pack")))
                        continue;
                    result.Add(kv.Value);
                }
            }
            return result;
        }

        private static List<string> DiscoverModDepthMaps(WorkshopMod[] resolved)
        {
            var byName = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (var mod in resolved)
            {
                foreach (string media in ModMediaRoots(mod))
                {
                    string dm = Path.Combine(media, "depthmaps");
                    if (!Directory.Exists(dm)) continue;
                    foreach (string f in Directory.GetFiles(dm, "*.png"))
                        byName[Path.GetFileName(f)] = f;
                }
            }
            return byName.Values.ToList();
        }

        // Merges binary tdef (.tiles) or PZPK (.pack) files: [4-byte magic][uint32 ver][uint32 count][records...].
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

        private static List<DiscoveredMap> DiscoverMaps(WorkshopMod[] resolved)
        {
            var result = new List<DiscoveredMap>();
            foreach (var mod in resolved)
            {
                var byName = new Dictionary<string, DiscoveredMap>(StringComparer.OrdinalIgnoreCase);
                foreach (string media in ModMediaRoots(mod))
                {
                    string mapsRoot = Path.Combine(media, "maps");
                    if (!Directory.Exists(mapsRoot)) continue;
                    foreach (string mapDir in Directory.GetDirectories(mapsRoot))
                    {
                        string infoPath = Path.Combine(mapDir, "map.info");
                        if (!File.Exists(infoPath)) continue;
                        string dirName = Path.GetFileName(mapDir);
                        var dm = new DiscoveredMap {
                            ModId = mod.Id,
                            MapDirName = dirName,
                            Folder = mapDir,
                            Title = dirName.Replace('_', ' '),
                            Description = "",
                            IsB42 = media.IndexOf("\\42\\", StringComparison.OrdinalIgnoreCase) >= 0 ||
                                    (mod.ContentVersion != null && mod.ContentVersion.StartsWith("42", StringComparison.OrdinalIgnoreCase))
                        };
                        ParseMapInfo(infoPath, dm);
                        string descFile = Path.Combine(mapDir, "description.txt");
                        if (File.Exists(descFile))
                        {
                            try { dm.Description = File.ReadAllText(descFile, Encoding.UTF8).Trim(); } catch { }
                        }
                        foreach (string f in Directory.GetFiles(mapDir))
                        {
                            string fn = Path.GetFileName(f);
                            if (fn.EndsWith(".lotheader", StringComparison.OrdinalIgnoreCase) ||
                                fn.EndsWith(".lotpack", StringComparison.OrdinalIgnoreCase) ||
                                (fn.StartsWith("chunkdata_", StringComparison.OrdinalIgnoreCase) && fn.EndsWith(".bin", StringComparison.OrdinalIgnoreCase)))
                                dm.CellFiles.Add(f);
                        }
                        string obj = Path.Combine(mapDir, "objects.lua");
                        if (File.Exists(obj)) dm.ObjectsLua = obj;
                        string sp = Path.Combine(mapDir, "spawnpoints.lua");
                        if (File.Exists(sp)) dm.SpawnPointsLua = sp;
                        byName[dirName] = dm;
                    }
                }
                result.AddRange(byName.Values);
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
                }
            }
            catch { }
        }

        private static bool RunPzrbakMapBake(string forkRoot, string pzrbak, string stockMedia,
            List<DiscoveredMap> maps, List<string> tileDefs, List<string> tilePacks, List<string> depthMaps, string cacheRoot)
        {
            string stage = Path.Combine(Path.GetDirectoryName(cacheRoot), "stage-" + Path.GetFileName(cacheRoot));
            try
            {
                if (Directory.Exists(stage)) DeleteStaging(stage);
                Directory.CreateDirectory(stage);

                bool hasCustomTileDefs = tileDefs.Count > 0;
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
                    LinkOrCopy(f, Path.Combine(stage, Path.GetFileName(f)));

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
                            if (!fn.Equals("newtiledefinitions.tiles", StringComparison.OrdinalIgnoreCase))
                                LinkOrCopy(f, Path.Combine(stageTd, fn));
                        }
                    }
                    MergeChunkedBinary("tdef", Path.Combine(stockTd, "newtiledefinitions.tiles"), tileDefs,
                        Path.Combine(stageTd, "newtiledefinitions.tiles"));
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
                    MergeChunkedBinary("PZPK", Path.Combine(stockTp, "Tiles2x.pack"), tilePacks,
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
                            foreach (string f in Directory.GetFiles(sub))
                                LinkOrCopy(f, Path.Combine(target, Path.GetFileName(f)));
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
                foreach (var dm in maps)
                {
                    foreach (string cellFile in dm.CellFiles)
                    {
                        string dest = Path.Combine(muldraugh, Path.GetFileName(cellFile));
                        if (File.Exists(dest)) File.Delete(dest);
                        LinkOrCopy(cellFile, dest);
                    }
                }

                Directory.CreateDirectory(cacheRoot);
                string pzreDir = Path.Combine(forkRoot, "pzre");
                // Pass 1: required map domains (town, basement, worldmap, tree_bands, zombie_nav, sprite_model).
                bool ok = RunPzrbakCommand(forkRoot, pzrbak,
                    "bake -media:\"" + stage + "\" -pzre:\"" + pzreDir + "\" -out:\"" + cacheRoot +
                    "\" -domain:town,basement,worldmap,tree_bands,zombie_nav,sprite_model -yes -progress:none",
                    900000);
                if (!ok) return false;

                // Pass 2 (best-effort): BC7-compressed tile atlas. Some mod packs have >1024px pages that
                // pzrbak's town_bc7 rejects; if this pass fails, pz.exe cleanly falls back to baked pages.twpg.cbor.
                RunPzrbakCommand(forkRoot, pzrbak,
                    "bake -media:\"" + stage + "\" -pzre:\"" + pzreDir + "\" -out:\"" + cacheRoot +
                    "\" -domain:town_bc7 -skip:town -yes -progress:none",
                    600000);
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

        private static bool RunPzrbakCommand(string forkRoot, string pzrbak, string arguments, int timeoutMs)
        {
            var psi = new ProcessStartInfo(pzrbak) {
                Arguments = arguments,
                WorkingDirectory = forkRoot,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true
            };
            using (var proc = Process.Start(psi))
            {
                if (proc == null) return false;
                var stderrTask = proc.StandardError.ReadToEndAsync();
                proc.StandardOutput.ReadToEnd();
                stderrTask.Wait(5000);
                proc.WaitForExit(timeoutMs);
                return proc.HasExited && proc.ExitCode == 0;
            }
        }

        private static int MergeSpawns(string baseSpawnsPath, string outSpawnsPath, List<DiscoveredMap> maps)
        {
            string existing = File.ReadAllText(baseSpawnsPath, Encoding.UTF8);
            var existingRegions = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (Match m in Regex.Matches(existing, @"(?m)^region\s+(\S+)"))
                existingRegions.Add(m.Groups[1].Value.Trim());

            var sb = new StringBuilder(existing);
            if (!existing.EndsWith("\n", StringComparison.Ordinal))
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

        private static string ComputeCacheKey(string pzrbak, string forkRoot, List<DiscoveredMap> maps,
            List<string> tileDefs, List<string> tilePacks)
        {
            var sb = new StringBuilder();
            sb.Append("mapbake-v4\n");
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
            foreach (string f in tileDefs.Concat(tilePacks))
            {
                var fi = new FileInfo(f);
                sb.Append("tile:").Append(Path.GetFileName(f)).Append(':').Append(fi.Length).Append(':').Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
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
    }
}
