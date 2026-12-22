using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

namespace PzreWorkshopBridge
{
    internal static class TownTileBake
    {
        private const string CatalogFile = @"town\catalog.twnc.cbor";
        private const string PageFile = @"town\pages.twpg.cbor";
        private const string DepthFile = @"town\depth.twnd.cbor";
        private const string PropertyFile = @"town\workshop_tiles.tsv";
        private const string TexturePacks = @"texturepacks\";
        private const string Media = @"media\";
        private const int SpriteStride = 36;
        private const int PageSize = 1024;
        private const int PageGutter = 2;
        private const int PageLimit = 2046;
        private const int SpriteLimit = 65535;
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        private static readonly string[] Outputs = { CatalogFile, PageFile, DepthFile, PropertyFile };

        private sealed class Sources
        {
            internal readonly List<string> Definitions = new List<string>();
            internal readonly List<string> Packs = new List<string>();
            internal int Missing;
        }

        private sealed class AtlasSprite
        {
            internal int Page;
            internal int X;
            internal int Y;
            internal WorkshopTiles.Region Source;
        }

        private sealed class Atlas
        {
            internal readonly List<byte[]> Png = new List<byte[]>();
            internal readonly Dictionary<string, AtlasSprite> Sprites = new Dictionary<string, AtlasSprite>(StringComparer.Ordinal);
        }

        internal static bool IsInput(string path)
        {
            path = path.Replace('/', '\\');
            if (!path.StartsWith(Media, StringComparison.OrdinalIgnoreCase))
                return false;
            string relative = path.Substring(Media.Length);
            return (relative.StartsWith(TexturePacks, StringComparison.OrdinalIgnoreCase) &&
                    relative.EndsWith(".pack", StringComparison.OrdinalIgnoreCase)) ||
                (relative.IndexOf('\\') < 0 && (relative.EndsWith(".tiles", StringComparison.OrdinalIgnoreCase) ||
                    relative.EndsWith(".tiles.txt", StringComparison.OrdinalIgnoreCase)));
        }

        internal static string[] Prepare(string fork, string runtime, IEnumerable<WorkshopMod> mods, out string message)
        {
            message = null;
            try
            {
                return PrepareAssets(fork, runtime, ReadSources(mods), out message);
            }
            catch (Exception error)
            {
                if (!AssetError(error))
                    throw;
                message = "Workshop tiles could not be prepared. " + error.Message;
                return new string[0];
            }
        }

        private static bool AssetError(Exception error)
        {
            return error is IOException || error is UnauthorizedAccessException || error is InvalidDataException ||
                error is ArgumentException || error is ExternalException || error is OverflowException;
        }

        private static Sources ReadSources(IEnumerable<WorkshopMod> mods)
        {
            var result = new Sources();
            foreach (var mod in mods)
            {
                var files = (mod.TileSources ?? new KeyValuePair<string, string>[0])
                    .ToDictionary(file => file.Key.Replace('/', '\\'), file => file.Value, Paths);
                var declared = new HashSet<string>(Paths);
                foreach (string manifest in new[] { Path.Combine(mod.Folder, "common", "mod.info"), mod.Manifest }.Distinct(Paths))
                {
                    if (!File.Exists(manifest))
                        continue;
                    foreach (string line in File.ReadLines(manifest))
                    {
                        int equal = line.IndexOf('=');
                        if (equal < 0)
                            continue;
                        string field = line.Substring(0, equal).Trim();
                        if (!Paths.Equals(field, "tiledef") && !Paths.Equals(field, "pack"))
                            continue;
                        string name = line.Substring(equal + 1).Trim().Split(new[] { ' ', '\t', '#' }, 2)[0];
                        if (!WorkshopTiles.SpriteName(name) || !declared.Add(field + "\t" + name))
                            continue;
                        string source;
                        if (Paths.Equals(field, "tiledef"))
                        {
                            if (files.TryGetValue(Media + name + ".tiles", out source) ||
                                files.TryGetValue(Media + name + ".tiles.txt", out source))
                                result.Definitions.Add(source);
                            else
                                ++result.Missing;
                        }
                        else
                        {
                            string prefix = Media + TexturePacks + name;
                            bool basePack = files.TryGetValue(prefix + ".pack", out source);
                            if (basePack)
                                result.Packs.Add(source);
                            if (files.TryGetValue(prefix + "2x.pack", out source))
                                result.Packs.Add(source);
                            else if (!basePack)
                                ++result.Missing;
                        }
                    }
                }
            }
            return result;
        }

        private static string[] PrepareAssets(string fork, string runtime, Sources sources, out string message)
        {
            message = null;
            string baked = Path.Combine(runtime, "baked");
            string[] originals = Outputs.Take(3).Select(file => Path.Combine(fork, "data", file)).ToArray();
            if (sources.Packs.Count == 0 && sources.Definitions.Count == 0 &&
                (!Directory.Exists(baked) || !Directory.EnumerateFiles(baked, "town-sprites-*.ids").Any()))
                return new string[0];

            var catalog = new TownPack(originals[0], "TWNC", 6);
            var pages = new TownPack(originals[1], "TWPG", 1);
            var depth = new TownPack(originals[2], "TWND", 2);
            var names = Utf8.GetString(catalog.Read("names")).Split(new[] { '\n' }, StringSplitOptions.RemoveEmptyEntries);
            byte[] stockSprites = catalog.Read("sprites");
            int stockPages = pages.Length("index") / 16;
            if (pages.Against == null || !catalog.Stamp.SequenceEqual(pages.Against) || stockPages < 1 ||
                pages.Length("index") != stockPages * 16 || depth.Length("index") != stockPages * 8 ||
                stockSprites.Length != names.Length * SpriteStride || catalog.Length("collide") != names.Length * 4 ||
                catalog.Length("smashed") != names.Length * 2 || names.Length >= SpriteLimit)
                throw new InvalidDataException("The installed town catalog, textures, and depth index disagree.");

            var stock = new Dictionary<string, int>(StringComparer.Ordinal);
            for (int id = 0; id < names.Length; ++id)
                stock.Add(names[id], id);
            var definitions = new Dictionary<string, Dictionary<string, string>>(StringComparer.Ordinal);
            var regions = new Dictionary<string, WorkshopTiles.Region>(StringComparer.Ordinal);
            foreach (string file in sources.Definitions.Distinct(Paths))
                Accumulate(() => WorkshopTiles.ReadDefinitions(file, definitions), sources);
            var expected = new HashSet<string>(stock.Keys.Concat(definitions.Keys), StringComparer.Ordinal);
            foreach (string file in sources.Packs.Distinct(Paths))
                Accumulate(() => WorkshopTiles.ReadTexturePack(file, expected, regions), sources);
            foreach (string name in regions.Where(entry => entry.Value.Width * entry.Value.Scale > PageSize - 2 * PageGutter ||
                entry.Value.Height * entry.Value.Scale > PageSize - 2 * PageGutter).Select(entry => entry.Key).ToArray())
            {
                regions.Remove(name);
                ++sources.Missing;
            }

            Directory.CreateDirectory(baked);
            string ledger = Path.Combine(baked, "town-sprites-" + Hex(catalog.Stamp) + ".ids");
            using (LockLedger(ledger + ".lock"))
            {
                var assigned = File.Exists(ledger) ? new List<string>(File.ReadAllLines(ledger, Utf8)) : new List<string>();
                var mapped = new HashSet<string>(assigned, StringComparer.Ordinal);
                if (assigned.Any(name => !WorkshopTiles.SpriteName(name) || stock.ContainsKey(name)) || mapped.Count != assigned.Count)
                    throw new InvalidDataException("The Workshop town sprite IDs are invalid.");
                int existing = assigned.Count;
                assigned.AddRange(regions.Keys.Where(name => !stock.ContainsKey(name) && !mapped.Contains(name))
                    .OrderBy(name => name, StringComparer.Ordinal));
                if (regions.Count == 0 && assigned.Count == 0 && !definitions.Keys.Any(stock.ContainsKey))
                {
                    message = sources.Missing == 0 ? null : "No Workshop town tiles matched a supported texture page.";
                    return new string[0];
                }
                if (assigned.Count > SpriteLimit - names.Length)
                    throw new InvalidDataException("The Workshop town catalog exceeds the fork's sprite ID range.");
                string key = Fingerprint(originals, sources, assigned);
                string cache = Path.Combine(baked, key);
                bool cached = BakeCache.Complete(cache, Outputs);
                if (!cached)
                    Build(baked, cache, catalog, pages, depth, stock, stockSprites, stockPages, definitions, regions, assigned);
                if (assigned.Count != existing)
                    ForkInstall.WriteAtomic(ledger, Utf8.GetBytes(string.Join("\n", assigned) + "\n"));
                message = (cached ? "Reused" : "Prepared") + " Workshop town sprites for " + regions.Count + " texture entries.";
                if (sources.Missing != 0)
                    message += " The profile skipped " + sources.Missing + " missing or unsupported asset declarations.";
                return Outputs.Select(file => {
                    string relative = file.Replace('\\', '/');
                    return "asset\tdata/" + relative + "\tworkshop-bridge/runtime/baked/" + key + "/" + relative;
                }).ToArray();
            }
        }

        private static void Accumulate(Action action, Sources sources)
        {
            try { action(); }
            catch (Exception error)
            {
                if (!AssetError(error))
                    throw;
                ++sources.Missing;
            }
        }

        private static FileStream LockLedger(string path)
        {
            for (int retry = 0; ; ++retry)
            {
                try { return new FileStream(path, FileMode.OpenOrCreate, FileAccess.Write, FileShare.None); }
                catch (IOException error)
                {
                    int code = error.HResult & 0xffff;
                    if (retry >= 100 || (code != 32 && code != 33))
                        throw;
                    Thread.Sleep(50);
                }
            }
        }

        private static string Fingerprint(IEnumerable<string> originals, Sources sources, IEnumerable<string> assigned)
        {
            using (var sha = SHA256.Create())
            using (var hashing = new CryptoStream(Stream.Null, sha, CryptoStreamMode.Write))
            using (var output = new BinaryWriter(hashing, Utf8, true))
            {
                output.Write("PZRE-town-sprites-4");
                foreach (string path in originals.Concat(sources.Definitions).Concat(sources.Packs).Distinct(Paths))
                {
                    output.Write(path);
                    using (var input = File.OpenRead(path))
                    {
                        output.Write(input.Length);
                        input.CopyTo(hashing);
                    }
                }
                foreach (string name in assigned)
                    output.Write(name);
                output.Flush();
                hashing.FlushFinalBlock();
                return "town-tiles-" + Hex(sha.Hash);
            }
        }

        private static string Hex(byte[] data)
        {
            return BitConverter.ToString(data).Replace("-", "").ToLowerInvariant();
        }

        private static void Build(string baked, string cache, TownPack catalog, TownPack pages, TownPack depth,
            Dictionary<string, int> stock, byte[] sprites, int stockPages,
            Dictionary<string, Dictionary<string, string>> definitions, Dictionary<string, WorkshopTiles.Region> regions,
            List<string> assigned)
        {
            string stage = Path.Combine(baked, ".town-" + Guid.NewGuid().ToString("N"));
            try
            {
                var atlas = PackAtlas(stockPages, regions);
                if (stockPages + atlas.Png.Count > PageLimit)
                    throw new InvalidDataException("The Workshop textures exceed the fork's town page range.");
                var ids = new Dictionary<string, int>(stock, StringComparer.Ordinal);
                foreach (string name in assigned)
                    ids.Add(name, ids.Count);
                var drawable = new Dictionary<string, int>(stock, StringComparer.Ordinal);
                foreach (string name in atlas.Sprites.Keys)
                    drawable[name] = ids[name];

                var extended = new byte[ids.Count * SpriteStride];
                Buffer.BlockCopy(sprites, 0, extended, 0, sprites.Length);
                using (var output = new BinaryWriter(new MemoryStream(extended)))
                {
                    foreach (var entry in atlas.Sprites)
                    {
                        int id = ids[entry.Key];
                        output.BaseStream.Position = id * SpriteStride;
                        WriteRegion(output, entry.Value);
                        if (id >= stock.Count)
                            TownTileProperties.WriteSprite(output, entry.Key, definitions[entry.Key], drawable);
                    }
                    foreach (string name in assigned.Where(name => !atlas.Sprites.ContainsKey(name)))
                    {
                        output.BaseStream.Position = ids[name] * SpriteStride + 32;
                        output.Write(ushort.MaxValue);
                    }
                }
                var replace = new Dictionary<string, byte[]> { { "sprites", extended } };
                var extra = TownTileProperties.Extend(catalog, assigned, definitions, ids, drawable);
                catalog.Write(Path.Combine(stage, CatalogFile), replace, extra);

                var pageRows = new byte[atlas.Png.Count * 16];
                using (var output = new BinaryWriter(new MemoryStream(pageRows)))
                {
                    int offset = pages.Length("pages");
                    foreach (byte[] page in atlas.Png)
                    {
                        output.Write(offset);
                        output.Write(page.Length);
                        output.Write((ushort)PageSize);
                        output.Write((ushort)PageSize);
                        output.Write(0);
                        offset = checked(offset + page.Length);
                    }
                }
                pages.Write(Path.Combine(stage, PageFile), new Dictionary<string, byte[]>(),
                    new Dictionary<string, List<byte[]>> { { "index", new List<byte[]> { pageRows } }, { "pages", atlas.Png } });

                var depthRows = new byte[atlas.Png.Count * 8];
                var depthPages = new List<byte[]>();
                if (atlas.Png.Count != 0)
                {
                    // For sprites without authored depth, the native flat-depth map uses the zero sample.
                    byte[] emptyDepth = FlatDepth();
                    depthPages.Add(emptyDepth);
                    using (var output = new BinaryWriter(new MemoryStream(depthRows)))
                        for (int page = 0; page < atlas.Png.Count; ++page)
                        {
                            output.Write(depth.Length("pages"));
                            output.Write(emptyDepth.Length);
                        }
                }
                depth.Write(Path.Combine(stage, DepthFile), new Dictionary<string, byte[]>(),
                    new Dictionary<string, List<byte[]>> { { "index", new List<byte[]> { depthRows } }, { "pages", depthPages } });
                TownTileProperties.WriteOverlay(Path.Combine(stage, PropertyFile), definitions, drawable);
                BakeCache.Publish(stage, cache, Outputs);
            }
            finally
            {
                if (Directory.Exists(stage))
                    Directory.Delete(stage, true);
            }
        }

        private static Atlas PackAtlas(int stockPages, Dictionary<string, WorkshopTiles.Region> regions)
        {
            var result = new Atlas();
            if (regions.Count == 0)
                return result;
            using (var atlas = new Bitmap(PageSize, PageSize, PixelFormat.Format32bppArgb))
            using (var draw = Graphics.FromImage(atlas))
            {
                draw.CompositingMode = CompositingMode.SourceCopy;
                draw.InterpolationMode = InterpolationMode.NearestNeighbor;
                draw.PixelOffsetMode = PixelOffsetMode.Half;
                draw.Clear(Color.Transparent);
                int x = PageGutter, y = PageGutter, rowHeight = 0;
                foreach (var page in regions.GroupBy(entry => entry.Value.Page)
                    .OrderBy(group => group.Key.Path, Paths).ThenBy(group => group.Key.Offset))
                {
                    using (var serialized = new MemoryStream(page.Key.ReadPng(), false))
                    using (var source = Image.FromStream(serialized, false, true))
                    {
                        foreach (var entry in page.OrderByDescending(row => row.Value.Height * row.Value.Scale)
                            .ThenBy(row => row.Key, StringComparer.Ordinal))
                        {
                            var region = entry.Value;
                            int w = region.Width * region.Scale, h = region.Height * region.Scale;
                            if (x + w + PageGutter > PageSize)
                            {
                                x = PageGutter;
                                y += rowHeight + PageGutter;
                                rowHeight = 0;
                            }
                            if (y + h + PageGutter > PageSize)
                            {
                                result.Png.Add(Encode(atlas));
                                draw.Clear(Color.Transparent);
                                x = PageGutter;
                                y = PageGutter;
                                rowHeight = 0;
                            }
                            if (stockPages + result.Png.Count >= PageLimit)
                                throw new InvalidDataException("The Workshop textures exceed the fork's town page range.");
                            draw.DrawImage(source, new Rectangle(x, y, w, h), new Rectangle(region.X, region.Y,
                                region.Width, region.Height), GraphicsUnit.Pixel);
                            result.Sprites.Add(entry.Key, new AtlasSprite { Page = stockPages + result.Png.Count,
                                X = x, Y = y, Source = region });
                            x += w + PageGutter;
                            rowHeight = Math.Max(rowHeight, h);
                        }
                    }
                }
                if (result.Sprites.Count != 0)
                    result.Png.Add(Encode(atlas));
            }
            return result;
        }

        private static byte[] Encode(Bitmap image)
        {
            using (var stream = new MemoryStream())
            {
                image.Save(stream, ImageFormat.Png);
                return stream.ToArray();
            }
        }

        private static byte[] FlatDepth()
        {
            using (var output = new MemoryStream())
            {
                output.WriteByte(0x78);
                output.WriteByte(0x9c);
                int bytes = PageSize * PageSize;
                using (var compressed = new DeflateStream(output, CompressionLevel.Optimal, true))
                    compressed.Write(new byte[bytes], 0, bytes);
                uint adler = (uint)(bytes % 65521) << 16 | 1u;
                for (int shift = 24; shift >= 0; shift -= 8)
                    output.WriteByte((byte)(adler >> shift));
                return output.ToArray();
            }
        }

        private static void WriteRegion(BinaryWriter output, AtlasSprite tile)
        {
            output.Write((ushort)tile.Page);
            output.Write((ushort)tile.X);
            output.Write((ushort)tile.Y);
            output.Write((ushort)(tile.Source.Width * tile.Source.Scale));
            output.Write((ushort)(tile.Source.Height * tile.Source.Scale));
            output.Write((short)(tile.Source.OffsetX * tile.Source.Scale));
            output.Write((short)(tile.Source.OffsetY * tile.Source.Scale));
            output.BaseStream.Seek(2, SeekOrigin.Current); // Preserve the native renderer flags until property encoding.
            output.Write((ushort)(tile.Source.OriginalWidth * tile.Source.Scale));
            output.Write((ushort)(tile.Source.OriginalHeight * tile.Source.Scale));
        }
    }
}
