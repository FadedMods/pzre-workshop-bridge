using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Tasks;
using System.Text.RegularExpressions;
using System.Xml;

namespace PzreWorkshopBridge
{
    internal static class WardrobeBake
    {
        private const string Media = @"media\";
        private const string Archive = @"zombie\wardrobe.zmsh.cbor";
        private const string Grooming = @"zombie\grooming.txt";
        private const string Body = @"zombie\MaleBody.x";
        private const string FileGuids = "fileGuidTable.xml";
        private const string Outfits = @"clothing\clothing.xml";
        private const string HairStyles = @"hairStyles\hairStyles.xml";
        private const string BeardStyles = @"hairStyles\beardStyles.xml";
        private const string ModelRoot = @"models_X\";
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly Encoding Utf8 = new UTF8Encoding(false);
        private static readonly string[] Inputs = {
            "clothing", "hairStyles", @"models_X\Skinned", @"models_X\Static",
            @"textures\Body", @"textures\Clothes", @"textures\BloodTextures", @"textures\BodyDmg",
            @"textures\HoleTextures", @"textures\patches", @"textures\shirtdecals"
        };
        private static readonly string[] StockInputs = {
            "models", "items", "scripts", @"lua\shared\Translate\EN", @"textures\WorldItems"
        };
        private static readonly string[] Definitions = {
            @"lua\shared\Definitions\HairOutfitDefinitions.lua", @"lua\shared\Definitions\UnderwearDefinition.lua",
            @"lua\shared\Definitions\MakeUpDefinitions.lua", @"lua\shared\NPCs\BodyLocations.lua",
            @"lua\shared\NPCs\ZombiesZoneDefinition.lua", @"lua\shared\Definitions\DefaultClothing.lua",
            @"lua\shared\NPCs\MainCreationMethods.lua"
        };
        private static readonly string[] NativeInputs = {
            @"vehicles\vehicles.txt", @"town\zones.txt", @"items\items.txt", @"items\color_rolls.txt"
        };
        private const string PrebakedDependencies = " -skip:town,vehicles,items";

        internal static bool IsInput(string path)
        {
            return Paths.Equals(path, Media + FileGuids) || IsVisualInput(path) ||
                path.StartsWith(Media + ModelRoot, StringComparison.OrdinalIgnoreCase);
        }

        internal static bool IsVisualInput(string path)
        {
            if (!path.StartsWith(Media, StringComparison.OrdinalIgnoreCase)) return false;
            string relative = path.Substring(Media.Length);
            // Packs can namespace their Clothes tree, including mask sets.
            // Keep the media-relative path used by the clothing XML.
            if (relative.StartsWith(@"textures\", StringComparison.OrdinalIgnoreCase) &&
                relative.EndsWith(".png", StringComparison.OrdinalIgnoreCase) &&
                relative.IndexOf(@"\Clothes\", StringComparison.OrdinalIgnoreCase) >= 0)
                return true;
            return Definitions.Contains(relative, Paths) ||
                Inputs.Any(directory => relative.StartsWith(directory + "\\", StringComparison.OrdinalIgnoreCase));
        }

        internal static string[] Prepare(string fork, string runtime, Catalog catalog, IEnumerable<WorkshopMod> mods,
            IEnumerable<string> profile, Dictionary<string, string> aliases, out string message)
        {
            message = null;
            var selected = mods.SelectMany(mod => mod.WardrobeSources ?? new KeyValuePair<string, string>[0]).ToArray();
            if (!selected.Any(entry => IsVisualInput(entry.Key))) return new string[0];

            string stage = null;
            string log = null;
            try
            {
                string stock = catalog.StockFolders().Select(folder => Path.Combine(folder, "media"))
                    .FirstOrDefault(folder => File.Exists(Path.Combine(folder, Outfits)));
                string baker = Path.Combine(fork, "pzrbak.exe");
                if (stock == null || !File.Exists(baker))
                    throw new IOException("Wardrobe conversion needs Build 42 clothing data and pzrbak.exe.");

                var files = new Dictionary<string, string>(Paths);
                foreach (string directory in Inputs.Concat(StockInputs))
                {
                    string root = Path.Combine(stock, directory);
                    if (Directory.Exists(root))
                        foreach (string file in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories))
                            files[file.Substring(stock.Length + 1)] = file;
                }
                string stockTexturesRoot = Path.Combine(stock, "textures");
                if (Directory.Exists(stockTexturesRoot))
                    foreach (string file in Directory.EnumerateFiles(stockTexturesRoot, "*.png", SearchOption.TopDirectoryOnly))
                        files[file.Substring(stock.Length + 1)] = file;
                foreach (string definition in Definitions.Concat(new[] { @"texturepacks\Tiles2x.pack" }))
                {
                    string file = Path.Combine(stock, definition);
                    if (File.Exists(file)) files[definition] = file;
                }
                var overrides = new HashSet<string>(Paths);
                foreach (var entry in selected)
                {
                    string relative = entry.Key.Substring(Media.Length);
                    if (IsVisualInput(entry.Key) && !Paths.Equals(relative, Outfits))
                        files[relative] = entry.Value;
                }
                foreach (var entry in mods.SelectMany(mod => mod.ItemSources))
                {
                    string relative = entry.Key.Substring(Media.Length);
                    if (relative.StartsWith(@"scripts\", StringComparison.OrdinalIgnoreCase) &&
                        relative.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
                    {
                        files[relative] = entry.Value;
                        overrides.Add(relative);
                    }
                }

                XmlDocument outfits = LoadXml(Path.Combine(stock, Outfits), "outfitManager");
                foreach (var entry in selected.Where(file => Paths.Equals(file.Key, Media + Outfits)))
                    MergeXml(outfits, LoadXml(entry.Value, "outfitManager"), node => node.Name + ":" + Field(node, "m_Name"));

                string hairStylesText = null;
                string stockHairPath = Path.Combine(stock, HairStyles);
                var modHairFiles = selected.Where(file => Paths.Equals(file.Key, Media + HairStyles)).ToArray();
                if (modHairFiles.Length > 0 && File.Exists(stockHairPath))
                {
                    XmlDocument hairDoc = LoadXml(stockHairPath, "hairStyles");
                    foreach (var entry in modHairFiles)
                        MergeXml(hairDoc, LoadXml(entry.Value, "hairStyles"), node => node.Name + ":" + Field(node, "name"));
                    hairStylesText = hairDoc.OuterXml;
                }

                string beardStylesText = null;
                string stockBeardPath = Path.Combine(stock, BeardStyles);
                var modBeardFiles = selected.Where(file => Paths.Equals(file.Key, Media + BeardStyles)).ToArray();
                if (modBeardFiles.Length > 0 && File.Exists(stockBeardPath))
                {
                    XmlDocument beardDoc = LoadXml(stockBeardPath, "beardStyles");
                    foreach (var entry in modBeardFiles)
                        MergeXml(beardDoc, LoadXml(entry.Value, "beardStyles"), node => node.Name + ":" + Field(node, "name"));
                    beardStylesText = beardDoc.OuterXml;
                }

                XmlDocument guids = LoadXml(Path.Combine(stock, FileGuids), "fileGuidTable");
                foreach (var entry in selected.Where(file => Paths.Equals(file.Key, Media + FileGuids)))
                    MergeXml(guids, LoadXml(entry.Value, "fileGuidTable"), node => Field(node, "guid"));
                var referencedModels = new HashSet<string>(Paths);
                var sharedSkins = new HashSet<string>(Paths);
                AddClothingGuids(guids, selected, referencedModels, sharedSkins);
                foreach (var entry in selected)
                {
                    string relative = entry.Key.Substring(Media.Length);
                    if (referencedModels.Contains(relative))
                        files[relative] = entry.Value;
                }

                var native = NativeInputs.Select(name => new KeyValuePair<string, string>(name,
                    BakeCache.NativeInput(fork, name, profile))).Where(file => File.Exists(file.Value)).ToArray();
                var inputs = files.Concat(native.Select(file => new KeyValuePair<string, string>("native/" + file.Key, file.Value)))
                    .Concat(new[] { new KeyValuePair<string, string>("pzrbak.exe", baker) }).ToArray();
                string outfitsText = outfits.OuterXml;
                string guidsText = guids.OuterXml;
                bool adaptTextures = sharedSkins.Count > 0 || selected.Any(file => IsWardrobeMask(file.Key.Substring(Media.Length)));
                string key = Fingerprint(inputs, outfitsText, guidsText, aliases, adaptTextures);
                string baked = Path.Combine(runtime, "baked");
                string cache = Path.Combine(baked, key);
                string manifest = Path.Combine(cache, "wardrobe-assets.txt");
                if (File.Exists(manifest))
                {
                    string[] cached = File.ReadAllLines(manifest);
                    if (cached.Contains(Archive, Paths) && cached.Contains(Body, Paths) && BakeCache.Complete(cache, cached))
                    {
                        message = "Reused the selected Workshop wardrobe and its textures.";
                        return ProfileRows(cache, key, cached, ref message);
                    }
                }

                Directory.CreateDirectory(baked);
                string nonce = Guid.NewGuid().ToString("N");
                // Deep stock asset paths must also fit inside the native baker's staging tree.
                stage = Path.Combine(fork, ".w-" + nonce);
                string media = Path.Combine(stage, "media");
                string output = Path.Combine(stage, "output");
                log = Path.Combine(baked, "wardrobe-" + nonce.Substring(0, 8) + ".log");
                Directory.CreateDirectory(media);
                var stageDirs = new HashSet<string>(Paths);
                foreach (var file in files)
                    stageDirs.Add(Path.GetDirectoryName(Path.Combine(media, file.Key)));
                foreach (var source in native)
                    stageDirs.Add(Path.GetDirectoryName(Path.Combine(output, source.Key)));
                foreach (string dir in stageDirs)
                    Directory.CreateDirectory(ForkInstall.FileSystemPath(dir));

                Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(2, Environment.ProcessorCount) }, file =>
                {
                    string dst = Path.Combine(media, file.Key);
                    bool safeReadOnlyPng = file.Key.EndsWith(".png", StringComparison.OrdinalIgnoreCase) &&
                        !IsWardrobeMask(file.Key);
                    if (safeReadOnlyPng)
                        CraftingBake.LinkOrCopy(file.Value, dst);
                    else
                        CraftingBake.Copy(file.Value, dst);
                });
                foreach (var source in native)
                    CraftingBake.Copy(source.Value, Path.Combine(output, source.Key));
                int resized = StageWardrobeMasks(files, stock, media);
                int shared = StageSharedSkins(media, sharedSkins);
                int convertedMeshes, unreadableMeshes;
                TranslateModels(files, stock, media, log, out convertedMeshes, out unreadableMeshes);
                File.WriteAllText(Path.Combine(media, FileGuids), guidsText, Utf8);
                File.WriteAllText(Path.Combine(media, Outfits), outfitsText, Utf8);
                if (hairStylesText != null)
                {
                    Directory.CreateDirectory(Path.Combine(media, "hairStyles"));
                    File.WriteAllText(Path.Combine(media, HairStyles), hairStylesText, Utf8);
                }
                if (beardStylesText != null)
                {
                    Directory.CreateDirectory(Path.Combine(media, "hairStyles"));
                    File.WriteAllText(Path.Combine(media, BeardStyles), beardStylesText, Utf8);
                }
                var customLocations = new Dictionary<string, string>(Paths);
                var modClothing = new HashSet<string>(selected.Where(IsClothingItem)
                    .Select(file => Path.GetFileNameWithoutExtension(file.Key)), Paths);
                foreach (string relative in overrides.OrderBy(path => path, Paths))
                {
                    string script = Path.Combine(media, relative);
                    ItemBake.RewriteAliases(script, aliases);
                    if (modClothing.Count != 0)
                        ItemBake.StageClothingLocations(script, modClothing, customLocations);
                }

                CraftingBake.Bake(baker, fork, media, output, log, "-domain:zombie" + PrebakedDependencies, 420000);
                if (selected.Any(file => file.Key.StartsWith(Media + @"hairStyles\", StringComparison.OrdinalIgnoreCase) ||
                    Paths.Equals(file.Key, Media + Definitions[2])))
                    CraftingBake.Bake(baker, fork, media, output, log, "-domain:grooming" + PrebakedDependencies, 120000);
                if (customLocations.Count != 0)
                    RestoreClothingLocations(Path.Combine(output, Archive), customLocations);
                var produced = OutputFiles(output).ToArray();
                if (!produced.Contains(Archive, Paths) || !produced.Contains(Body, Paths) ||
                    !produced.Any(file => file.StartsWith(@"textures\zombie\clothes\", StringComparison.OrdinalIgnoreCase)))
                    throw new InvalidDataException("The native wardrobe bake needs its mesh archive, skeleton and clothing textures together.");
                File.WriteAllLines(Path.Combine(output, "wardrobe-assets.txt"), produced, Utf8);
                BakeCache.PublishStaged(output, cache, produced.Concat(new[] { "wardrobe-assets.txt" }).ToArray());
                int bakedTextures = produced.Count(file => file.EndsWith(".png", StringComparison.OrdinalIgnoreCase));
                message = "Prepared the selected Workshop wardrobe and " + bakedTextures + " textures." +
                    (resized > 0 ? " Resized " + resized + " staged wardrobe masks and patches." : "") +
                    (shared > 0 ? " Separated " + shared + " shared clothing and player textures." : "") +
                    (convertedMeshes > 0 ? " Translated " + convertedMeshes + " mod models for the fork." : "") +
                    (unreadableMeshes > 0 ? " Left out " + unreadableMeshes + " models the fork cannot read (see " + log + ")." : "") +
                    (unreadableMeshes > 0 ? " Left out " + unreadableMeshes + " unreadable binary .X meshes." : "");
                return ProfileRows(cache, key, produced, ref message);
            }
            catch (Exception problem)
            {
                if (!(problem is IOException || problem is UnauthorizedAccessException || problem is InvalidDataException ||
                    problem is XmlException || problem is Win32Exception || problem is TimeoutException)) throw;
                message = "Workshop wardrobe conversion failed. " + problem.Message +
                    (log != null && File.Exists(log) ? " See " + log + "." : "");
                return new string[0];
            }
            finally
            {
                if (stage != null && Directory.Exists(stage))
                {
                    try { Directory.Delete(stage, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        // Every mod model in the staged media goes through ModelTranslate, so pzrbak sees what the game would load.
        // A mod .X becomes comment-free text; one pzrbak would still refuse gives way to the stock file it replaced,
        // or is left out as a missing model, instead of failing the bake. A mod FBX is what the game loads first
        // (name.fbx before name.x), so it becomes that name's .X. A body (Skinned/MaleBody, FemaleBody) keeps the
        // stock skeleton, which the fork builds the player from. Each refusal is written to the bake log.
        private static void TranslateModels(Dictionary<string, string> files, string stock, string media, string log,
            out int translated, out int refused)
        {
            translated = 0;
            refused = 0;
            var notes = new StringBuilder();
            string stockRoot = Path.GetFullPath(stock).TrimEnd('\\') + "\\";
            Func<string, bool> fromMod = source =>
                !Path.GetFullPath(source).StartsWith(stockRoot, StringComparison.OrdinalIgnoreCase);
            var models = files.Where(entry => entry.Key.StartsWith(ModelRoot, StringComparison.OrdinalIgnoreCase) &&
                fromMod(entry.Value)).ToArray();
            int localTranslated = 0;
            int localRefused = 0;
            var gate = new object();
            var parallelOptions = new ParallelOptions { MaxDegreeOfParallelism = Math.Max(2, Environment.ProcessorCount) };
            Parallel.ForEach(models.Where(entry => entry.Key.EndsWith(".x", StringComparison.OrdinalIgnoreCase)), parallelOptions, file =>
            {
                string staged = Path.Combine(media, file.Key);
                byte[] mesh = File.ReadAllBytes(staged);
                string problem;
                byte[] text = ModelTranslate.XForFork(mesh, out problem);
                if (text != null)
                {
                    if (!ReferenceEquals(text, mesh))
                    {
                        File.WriteAllBytes(staged, text);
                        System.Threading.Interlocked.Increment(ref localTranslated);
                    }
                    return;
                }
                System.Threading.Interlocked.Increment(ref localRefused);
                lock (gate) notes.Append("model: ").Append(file.Value).Append(": ").Append(problem).Append("\r\n");
                string original = Path.Combine(stock, file.Key);
                if (File.Exists(original)) File.Copy(original, staged, true);
                else File.Delete(staged);
            });
            var stagedX = files.Keys.Where(key => key.StartsWith(ModelRoot, StringComparison.OrdinalIgnoreCase) &&
                    key.EndsWith(".x", StringComparison.OrdinalIgnoreCase))
                .GroupBy(key => key.Substring(0, key.Length - 2), Paths).ToDictionary(group => group.Key, group => group.First(), Paths);
            Parallel.ForEach(models.Where(entry => entry.Key.EndsWith(".fbx", StringComparison.OrdinalIgnoreCase)), parallelOptions, file =>
            {
                string name = file.Key.Substring(0, file.Key.Length - 4);
                string target;
                if (!stagedX.TryGetValue(name, out target)) target = name + ".x";
                string body = Paths.Equals(name, ModelRoot + @"Skinned\MaleBody") || Paths.Equals(name, ModelRoot + @"Skinned\FemaleBody")
                    ? Path.Combine(stock, name + ".x") : null;
                string problem;
                byte[] text = ModelTranslate.FbxToX(File.ReadAllBytes(Path.Combine(media, file.Key)),
                    body != null && File.Exists(body) ? File.ReadAllBytes(body) : null, out problem);
                if (text == null)
                {
                    System.Threading.Interlocked.Increment(ref localRefused);
                    lock (gate) notes.Append("model: ").Append(file.Value).Append(": ").Append(problem).Append("\r\n");
                    return;
                }
                File.WriteAllBytes(Path.Combine(media, target), text);
                System.Threading.Interlocked.Increment(ref localTranslated);
            });
            Parallel.ForEach(models.Where(entry => entry.Key.EndsWith(".glb", StringComparison.OrdinalIgnoreCase)), parallelOptions, file =>
            {
                string name = file.Key.Substring(0, file.Key.Length - 4);
                string target;
                if (!stagedX.TryGetValue(name, out target)) target = name + ".x";
                string problem;
                byte[] text = GlbTranslate.GlbToX(File.ReadAllBytes(Path.Combine(media, file.Key)), out problem);
                if (text == null)
                {
                    System.Threading.Interlocked.Increment(ref localRefused);
                    lock (gate) notes.Append("model: ").Append(file.Value).Append(": ").Append(problem).Append("\r\n");
                    return;
                }
                File.WriteAllBytes(Path.Combine(media, target), text);
                System.Threading.Interlocked.Increment(ref localTranslated);
            });
            translated = localTranslated;
            refused = localRefused;
            if (notes.Length != 0)
                File.AppendAllText(log, notes.ToString());
        }

        private static bool IsWardrobeMask(string relative)
        {
            return relative.EndsWith(".png", StringComparison.OrdinalIgnoreCase) &&
                (relative.StartsWith(@"textures\patches\patches_", StringComparison.OrdinalIgnoreCase) ||
                 relative.StartsWith(@"textures\BloodTextures\BloodMask", StringComparison.OrdinalIgnoreCase) ||
                 relative.StartsWith(@"textures\HoleTextures\BloodMask", StringComparison.OrdinalIgnoreCase));
        }

        private static void ResizeImage(Bitmap source, Bitmap target)
        {
            using (var surface = Graphics.FromImage(target))
            using (var attributes = new ImageAttributes())
            {
                surface.CompositingMode = CompositingMode.SourceCopy;
                surface.InterpolationMode = InterpolationMode.HighQualityBicubic;
                surface.PixelOffsetMode = PixelOffsetMode.HighQuality;
                attributes.SetWrapMode(WrapMode.TileFlipXY);
                surface.DrawImage(source, new Rectangle(0, 0, target.Width, target.Height), 0, 0,
                    source.Width, source.Height, GraphicsUnit.Pixel, attributes);
            }
        }

        private static int StageWardrobeMasks(Dictionary<string, string> files, string stock, string media)
        {
            // The baker composites fixed-size fabric patches and packs each group of
            // body masks together. Mixed-resolution overrides must match their peers.
            int resized = 0;
            foreach (var file in files)
            {
                string relative = file.Key;
                if (!IsWardrobeMask(relative) || Paths.Equals(file.Value, Path.Combine(stock, relative)))
                    continue;
                string staged = Path.Combine(media, relative);
                try
                {
                    using (var target = new Bitmap(256, 256, PixelFormat.Format32bppArgb))
                    {
                        using (var source = new Bitmap(staged))
                        {
                            if (source.Width == 256 && source.Height == 256) continue;
                            ResizeImage(source, target);
                        }
                        target.Save(staged, ImageFormat.Png);
                        ++resized;
                    }
                }
                catch (Exception error)
                {
                    if (!(error is ArgumentException || error is OutOfMemoryException ||
                        error is System.Runtime.InteropServices.ExternalException)) throw;
                    throw new InvalidDataException("Unable to prepare the staged wardrobe image " + relative + ".", error);
                }
            }
            return resized;
        }

        // Some actor mods declare empty named templates, then supply the
        // entire wardrobe through ItemVisuals. They need no baked clothing.
        internal static IEnumerable<string> ScriptOutfits(IEnumerable<WorkshopMod> mods)
        {
            var templates = new SortedDictionary<string, int>(StringComparer.Ordinal);
            foreach (var file in mods.SelectMany(mod => mod.WardrobeSources ?? new KeyValuePair<string, string>[0])
                .Where(entry => Paths.Equals(entry.Key, Media + Outfits)))
            {
                XmlDocument xml;
                try { xml = LoadXml(file.Value, "outfitManager"); }
                catch (XmlException) { continue; }
                catch (IOException) { continue; }
                catch (InvalidDataException) { continue; }
                catch (UnauthorizedAccessException) { continue; }
                foreach (var row in xml.DocumentElement.ChildNodes.OfType<XmlElement>())
                {
                    int sex = row.Name == "m_MaleOutfits" ? 1 : row.Name == "m_FemaleOutfits" ? 2 : 0;
                    var name = Field(row, "m_Name");
                    if (sex == 0 || name.Length == 0 || name.Length > 128 || name.Any(char.IsControl)) continue;
                    int flags;
                    templates.TryGetValue(name, out flags);
                    bool empty = row["m_items"] == null && row["m_Items"] == null &&
                        Field(row, "m_Top").Equals("false", StringComparison.OrdinalIgnoreCase) &&
                        Field(row, "m_Pants").Equals("false", StringComparison.OrdinalIgnoreCase);
                    templates[name] = empty ? flags | sex : flags & ~sex;
                }
            }
            foreach (var pair in templates.Where(pair => pair.Value != 0).Take(8192))
                yield return "outfit-template\t" + pair.Value + "\t" + pair.Key;

            if (!templates.Values.Any(sex => sex != 0)) yield break;
            // The fork does not run custom zombie animation graphs. Retain
            // contact markers only, never arbitrary XML commands or scripts.
            var contacts = new SortedDictionary<string, int>(StringComparer.Ordinal);
            foreach (var file in mods.SelectMany(mod => mod.AnimationSources ?? new KeyValuePair<string, string>[0])
                .Where(entry => entry.Key.StartsWith(@"media\AnimSets\zombie\bumped\", StringComparison.OrdinalIgnoreCase)))
            {
                XmlDocument xml;
                try { xml = LoadXml(file.Value, "animNode"); }
                catch (XmlException) { continue; }
                catch (IOException) { continue; }
                catch (InvalidDataException) { continue; }
                catch (UnauthorizedAccessException) { continue; }
                var node = xml.DocumentElement;
                var test = node.SelectSingleNode("m_Conditions[m_Name='BumpType']") as XmlElement;
                if (test == null) continue;
                var key = Field(test, "m_StringValue");
                if (key.Length == 0 || key.Length > 128 || key.Any(char.IsControl)) continue;
                foreach (XmlElement marker in node.SelectNodes("m_Events"))
                {
                    double fraction;
                    if (Field(marker, "m_EventName") == "SetVariable" && Field(marker, "m_ParameterValue") == "BanditHit=true" &&
                        double.TryParse(Field(marker, "m_TimePc"), NumberStyles.Float, CultureInfo.InvariantCulture, out fraction) &&
                        fraction > 0 && fraction <= 1)
                        contacts[key] = Math.Max(1, (int)Math.Round(100 * fraction));
                }
            }
            foreach (var pair in contacts.Take(4096))
                yield return "bump-hit\t" + pair.Value.ToString(CultureInfo.InvariantCulture) + "\t" + pair.Key;
        }

        private static XmlDocument LoadXml(string file, string root)
        {
            var document = new XmlDocument { XmlResolver = null };
            var settings = new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit, XmlResolver = null };
            try
            {
                using (var reader = XmlReader.Create(file, settings))
                    document.Load(reader);
            }
            catch (XmlException)
            {
                // Some Workshop exporters declare UTF8 instead of UTF-8. Only retry
                // that exact alias, retaining strict decoding and XML validation.
                using (var text = new StreamReader(file, new UTF8Encoding(false, true), true))
                {
                    var header = new char[256];
                    var prefix = new string(header, 0, text.ReadBlock(header, 0, header.Length));
                    if (!Regex.IsMatch(prefix, @"\A<\?xml\s+[^?]*\bencoding\s*=\s*(['""])utf8\1",
                        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                        throw;
                    text.DiscardBufferedData();
                    text.BaseStream.Position = 0;
                    if (text.Peek() == 0xfeff)
                        text.Read();
                    using (var reader = XmlReader.Create(text, settings))
                        document.Load(reader);
                }
            }
            if (document.DocumentElement == null || document.DocumentElement.Name != root)
                throw new InvalidDataException("Unexpected wardrobe input in " + file + ".");
            return document;
        }

        private static string Field(XmlElement node, string name)
        {
            return node[name] == null ? "" : node[name].InnerText.Trim();
        }

        private static void MergeXml(XmlDocument target, XmlDocument source, Func<XmlElement, string> identity)
        {
            var root = target.DocumentElement;
            var existing = root.ChildNodes.OfType<XmlElement>().GroupBy(identity, Paths)
                .ToDictionary(group => group.Key, group => group.Last(), Paths);
            foreach (var entry in source.DocumentElement.ChildNodes.OfType<XmlElement>())
            {
                string id = identity(entry);
                if (id.Length == 0) continue;
                var added = (XmlElement)target.ImportNode(entry, true);
                XmlElement previous;
                if (existing.TryGetValue(id, out previous)) root.ReplaceChild(added, previous);
                else root.AppendChild(added);
                existing[id] = added;
            }
        }

        private static readonly Regex PlayerSkin = new Regex(@"\ABody/(?:MaleBody0[1-5]a?|FemaleBody0[1-5])\z",
            RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

        private static IEnumerable<XmlElement> SharedSkinNodes(XmlElement clothing)
        {
            return clothing.ChildNodes.OfType<XmlElement>().Where(node =>
                (node.Name == "textureChoices" || node.Name == "m_BaseTextures") &&
                PlayerSkin.IsMatch(node.InnerText.Trim().Replace('\\', '/')));
        }

        private static int StageSharedSkins(string media, IEnumerable<string> files)
        {
            // The baker emits each player skin unconditionally. A garment reusing
            // a skin would move the identical output twice, aborting the entire bake.
            var copied = new HashSet<string>(Paths);
            foreach (string relative in files)
            {
                string staged = Path.Combine(media, relative);
                var doc = LoadXml(staged, "clothingItem");
                bool changed = false;
                foreach (var node in SharedSkinNodes(doc.DocumentElement).ToArray())
                {
                    string name = Path.GetFileName(node.InnerText.Trim().Replace('/', '\\'));
                    string alias = "PzreClothingSkins/" + name;
                    string target = Path.Combine(media, "textures", alias + ".png");
                    if (copied.Add(name))
                    {
                        if (File.Exists(target))
                            throw new InvalidDataException("A clothing texture already uses the staged name " + alias + ".");
                        CraftingBake.Copy(Path.Combine(media, "textures", "Body", name + ".png"), target);
                    }
                    node.InnerText = alias;
                    changed = true;
                }
                if (!changed) continue;
                var declaration = doc.FirstChild as XmlDeclaration;
                if (declaration != null) declaration.Encoding = "utf-8";
                File.WriteAllText(staged, doc.OuterXml, Utf8);
            }
            return copied.Count;
        }

        private static void AddClothingGuids(XmlDocument guids, IEnumerable<KeyValuePair<string, string>> selected,
            HashSet<string> referencedModels, HashSet<string> sharedSkins)
        {
            var existing = new HashSet<string>(guids.DocumentElement.ChildNodes.OfType<XmlElement>()
                .Select(node => Field(node, "guid")), Paths);
            foreach (var entry in selected.Where(IsClothingItem).Reverse())
            {
                var clothing = LoadXml(entry.Value, "clothingItem").DocumentElement;
                if (SharedSkinNodes(clothing).Any())
                    sharedSkins.Add(entry.Key.Substring(Media.Length));
                foreach (string field in new[] { "m_MaleModel", "m_FemaleModel" })
                {
                    string model = Field(clothing, field).Replace('/', '\\').TrimStart('\\');
                    if (model.Length == 0) continue;
                    string relative = ModelRoot + model;
                    if (Path.GetExtension(model).Length == 0)
                    {
                        foreach (string extension in new[] { ".x", ".fbx", ".glb", ".obj" })
                            referencedModels.Add(relative + extension);
                    }
                    else
                        referencedModels.Add(relative);
                }
                string guid = Field(clothing, "m_GUID");
                if (guid.Length == 0 || !existing.Add(guid)) continue;
                var file = guids.CreateElement("files");
                var path = guids.CreateElement("path");
                path.InnerText = entry.Key.Replace('\\', '/');
                file.AppendChild(path);
                var id = guids.CreateElement("guid");
                id.InnerText = guid;
                file.AppendChild(id);
                guids.DocumentElement.AppendChild(file);
            }
        }

        private static bool IsClothingItem(KeyValuePair<string, string> file)
        {
            return file.Key.StartsWith(Media + @"clothing\clothingItems\", StringComparison.OrdinalIgnoreCase) &&
                file.Key.EndsWith(".xml", StringComparison.OrdinalIgnoreCase);
        }

        private static void RestoreClothingLocations(string path, Dictionary<string, string> customLocations)
        {
            var wardrobe = new TownPack(path, "ZMSH", 2);
            var rows = Utf8.GetString(wardrobe.Read("outfits")).Split('\n').ToList();
            var ids = new Dictionary<string, string>(Paths);
            int nextId = 0;
            int insertAt = 0;
            for (int index = 0; index < rows.Count; ++index)
            {
                if (!rows[index].StartsWith("location ", StringComparison.Ordinal))
                    continue;
                string[] fields = rows[index].Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                int id;
                if (fields.Length != 4 || !int.TryParse(fields[1], NumberStyles.None, CultureInfo.InvariantCulture, out id))
                    throw new InvalidDataException("The baked wardrobe has an invalid body location.");
                ids.Add(fields[2], fields[1]);
                nextId = Math.Max(nextId, checked(id + 1));
                insertAt = index + 1;
            }
            if (insertAt == 0)
                throw new InvalidDataException("The baked wardrobe has no body locations.");

            var added = new List<string>();
            bool changed = false;
            for (int index = insertAt; index < rows.Count; ++index)
            {
                if (!rows[index].StartsWith("item ", StringComparison.Ordinal))
                    continue;
                string[] fields = rows[index].Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                string location;
                if (fields.Length < 4 || !customLocations.TryGetValue(fields[2], out location))
                    continue;
                string id;
                if (!ids.TryGetValue(location, out id))
                {
                    id = (nextId++).ToString(CultureInfo.InvariantCulture);
                    ids.Add(location, id);
                    added.Add("location " + id + " " + location + " 0");
                }
                fields[3] = id;
                rows[index] = string.Join(" ", fields);
                changed = true;
            }
            if (!changed)
                return;

            rows.InsertRange(insertAt, added);
            string restored = path + ".restored";
            var sections = new Dictionary<string, byte[]> { { "outfits", Utf8.GetBytes(string.Join("\n", rows)) } };
            wardrobe.Write(restored, sections, new Dictionary<string, List<byte[]>>());
            File.Replace(restored, path, null);
        }

        private static string Fingerprint(IEnumerable<KeyValuePair<string, string>> files, string outfits,
            string guids, Dictionary<string, string> aliases, bool adaptTextures)
        {
            using (var sha = SHA256.Create())
            using (var values = new MemoryStream())
            using (var writer = new BinaryWriter(values, Utf8, true))
            {
                // v8 stages top-level stock textures/*.png (emptyTexture, ClothingJeans, etc.) and textures/WorldItems.
                writer.Write("wardrobe-v8");
                if (adaptTextures)
                    writer.Write("wardrobe-textures-v1");
                writer.Write(outfits);
                writer.Write(guids);
                foreach (var file in files.OrderBy(entry => entry.Key, Paths))
                {
                    writer.Write(file.Key);
                    var info = new FileInfo(ForkInstall.FileSystemPath(file.Value));
                    writer.Write(info.Exists ? info.Length : -1L);
                    writer.Write(info.Exists ? info.LastWriteTimeUtc.Ticks : 0L);
                }
                foreach (var alias in aliases.OrderBy(entry => entry.Key, Paths))
                {
                    writer.Write(alias.Key);
                    writer.Write(alias.Value);
                }
                writer.Flush();
                values.Position = 0;
                return "wardrobe-" + BitConverter.ToString(sha.ComputeHash(values)).Replace("-", "").ToLowerInvariant();
            }
        }

        private static IEnumerable<string> OutputFiles(string output)
        {
            foreach (string file in new[] { Archive, Grooming, Body, @"textures\giblets.png" })
                if (File.Exists(Path.Combine(output, file))) yield return file;
            string textures = Path.Combine(output, @"textures\zombie");
            if (Directory.Exists(textures))
                foreach (string file in Directory.EnumerateFiles(textures, "*.png", SearchOption.AllDirectories).OrderBy(file => file, Paths))
                    yield return file.Substring(output.Length + 1);
        }

        // body_load reads BODY_TEX synchronously into a 4 MiB arena with four
        // bytes already used. Keep the full bake intact, including on cache hits.
        private static string StartupBody(string cache, string file)
        {
            const string small = "startup-body-v1.png";
            string output = Path.Combine(cache, small);
            if (File.Exists(ForkInstall.FileSystemPath(output))) return small;
            try
            {
                using (var source = new Bitmap(ForkInstall.FileSystemPath(Path.Combine(cache, file))))
                {
                    int width = source.Width, height = source.Height;
                    if ((long)width * height * 4 < 4194304) return file;
                    do
                    {
                        width = Math.Max(1, width / 2);
                        height = Math.Max(1, height / 2);
                    } while ((long)width * height * 4 >= 4194304);
                    using (var target = new Bitmap(width, height, PixelFormat.Format32bppArgb))
                    {
                        ResizeImage(source, target);
                        ForkInstall.WriteAtomic(output, stream => target.Save(stream, ImageFormat.Png));
                    }
                }
                return small;
            }
            catch (Exception error)
            {
                if (!(error is ArgumentException || error is OutOfMemoryException ||
                    error is System.Runtime.InteropServices.ExternalException)) throw;
                throw new InvalidDataException("Unable to prepare the startup body texture.", error);
            }
        }

        private static string[] ProfileRows(string cache, string key, IEnumerable<string> files, ref string message)
        {
            var rows = new List<string>();
            foreach (string entry in files)
            {
                string file = entry.Replace('\\', '/');
                string source = Paths.Equals(file, "textures/zombie/clothes/Body_MaleBody02a.png")
                    ? StartupBody(cache, file) : file;
                if (source != file) message += " Resized a cached skin to fit the startup texture buffer.";
                rows.Add("asset\tdata/" + file + "\tworkshop-bridge/runtime/baked/" + key + "/" + source);
            }
            return rows.ToArray();
        }
    }
}
