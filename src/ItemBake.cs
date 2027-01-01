using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

namespace PzreWorkshopBridge
{
    internal static partial class ItemBake
    {
        private static readonly string[] StockInputs = {
            "scripts", "items", "clothing", "models", "models_X", "inventory", "hairStyles",
            @"textures\WorldItems", @"textures\weapons", "texturepacks", "lua"
        };
        private static readonly string[] ModInputs = { "items", "clothing", "inventory", "hairStyles", "texturepacks", "models_X", "models", @"textures\WorldItems", @"textures\weapons" };
        private static readonly Regex AmmoTypeRegisterRx = new Regex(
            @"AmmoType\.register\s*\(\s*[""']([^""']+)[""']\s*,\s*[""']([^""']+)[""']\s*\)",
            RegexOptions.CultureInvariant);
        private static readonly Regex AmmoTypeFieldRx = new Regex(
            @"(?m)(^[ \t]*AmmoType[ \t]*=[ \t]*)([A-Za-z0-9_]+:[A-Za-z0-9_.\-]+)([ \t]*[,}\r\n])",
            RegexOptions.CultureInvariant);
        private const string WeaponsMesh = @"items\weapons.imsh.cbor";
        private const string WorldModels = @"items\world_models.wmdl.cbor";
        private const string BagModels = @"items\bag_models.zmsh.cbor";
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly HashSet<string> SuppressorMedia = new HashSet<string>(Paths) {
            @"media\models_X\WorldItems\Silencer_Ground.fbx",
            @"media\models_X\WorldItems\MetalPipeSilencer_Ground.fbx",
            @"media\models_X\weapons\firearm\SilencerRifle.fbx",
            @"media\models_X\weapons\firearm\SilencerBig.fbx",
            @"media\models_X\weapons\firearm\MetalPipeSilencer.fbx",
            @"media\textures\weapons\firearm\Silencer.png",
            @"media\textures\weapons\firearm\MetalBarMetalPipe.png"
        };
        private static readonly Regex Definition = new Regex(@"^[ \t]*item\s+[A-Za-z0-9_][\w.]*\s*\{",
            RegexOptions.Multiline | RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        // A bare inch mark in a display name cannot open a string spanning later items.
        private static readonly Regex ScriptToken = new Regex(@"/\*[\s\S]*?\*/|//[^\r\n]*|""(?:\\[^\r\n]|[^""\\\r\n])*""|[A-Za-z0-9_][\w.]*|[{}]",
            RegexOptions.CultureInvariant);
        private static readonly Regex Tags = new Regex(@"\GTags[ \t]*=[ \t]*([^,\r\n}]*)", RegexOptions.CultureInvariant);
        private static readonly Regex AccessoryField = new Regex(@"\G([A-Za-z]+)[ \t]*=[ \t]*([^,\r\n}]*)",
            RegexOptions.CultureInvariant);
        private static readonly Regex WardrobeField = new Regex(
            @"\G(ClothingItem|BodyLocation|CanBeEquipped)[ \t]*=[ \t]*""?([A-Za-z0-9_.:/-]+)""?(?=[ \t]*(?:[,}\r\n]|$))",
            RegexOptions.CultureInvariant);
        // One allowlist drives script selection and token parsing for stock and mod items.
        private static readonly HashSet<string> ItemMetadata = new HashSet<string>((
            "Map PoisonPower PoisonDetectionLevel HerbalistType " +
            "BodyLocation CanBeEquipped BiteDefense ScratchDefense BulletDefense WeightReduction MaxCapacity " +
            "DoubleClickRecipe Tooltip CanBandage CanBeActivated AmmoType MaxAmmo AmmoBox MagazineType Ranged PartType MountOn ModelWeaponPart Icon " +
            "AimingPerkCritModifier AimingPerkHitChanceModifier AimingPerkMinAngleModifier AimingPerkRangeModifier " +
            "AimingTime CritDmgMultiplier CriticalChance DoorDamage HitChance JamGunChance MaxDamage " +
            "MaxHitCount MaxRange MaxSightRange MinDamage MinRange MinSightRange ProjectileCount " +
            "ProjectileSpread ProjectileWeightCenter ReloadTime SoundRadius SoundVolume ToHitModifier " +
            "SwingTime MinAngle KnockdownMod RecoilDelay SplatNumber ConditionLowerChanceOneIn MaxAngle " +
            "ClipSize MinRangeRanged BaseSpeed EnduranceMod SoundGain TreeDamage SpentRoundCount " +
            "AmmoPerShoot CyclicRateMultiplier ShellFallSoundRadius PiercingBullets UseEndurance " +
            "RackAfterShot AngleFalloff RangeFalloff KnockBackOnNoDeath SplatBloodOnNoDeath DamageMakeHole MultipleHitConditionAffected " +
            "RoundChambered ContainsClip SpentRoundChambered Jammed TwoHandWeapon RequiresEquippedBothHands " +
            "IsAimedFirearm HaveChamber InsertAmmoStartSoundPlay WeaponSprite MuzzleFlashModelKey " +
            "SwingSound ClickSound RackSound ZombieHitSound HitSound EquipSound FireMode WeaponReloadType FireModePossibilities InsertAmmoSound " +
            "EjectAmmoSound BringToBearSound OnCreate").Split(' '), Paths);
        private static readonly Regex ItemTextField = new Regex(
            @"\G([a-zA-Z0-9_]+)[ \t]*=[ \t]*([^,}\r\n]*)", RegexOptions.CultureInvariant);
        private const string Generated = @"scripts\generated\items\";
        private const string Items = @"items\items.txt";
        private const string Icons = @"textures\items\icons.png";

        private sealed class Declaration
        {
            public string Module { get; set; }
            public Match Name { get; set; }
            public int Start { get; set; }
            public int BodyStart { get; set; }
            public int BodyEnd { get; set; }
            public string Icon { get; set; }
            public string[] Tags { get; set; }
            public Dictionary<string, string> Accessory { get; set; }
            public string ClothingItem { get; set; }
            public Group BodyLocation { get; set; }
            public Group EquippedLocation { get; set; }
            public Dictionary<string, string> Text { get; set; }
            public List<string> ModelParts { get; set; }
            public string FullName { get { return Module + "." + Name.Value; } }
        }

        internal static bool IsModInput(string path)
        {
            return IsScript(path) || SuppressorMedia.Contains(path) ||
                path.StartsWith(@"media\lua\shared\Translate\EN\", StringComparison.OrdinalIgnoreCase) ||
                ModInputs.Any(folder => path.StartsWith(@"media\" + folder + "\\", StringComparison.OrdinalIgnoreCase)) ||
                (path.StartsWith(@"media\textures\", StringComparison.OrdinalIgnoreCase) &&
                    Path.GetFileName(path).StartsWith("Item_", StringComparison.OrdinalIgnoreCase));
        }

        internal static string[] Prepare(string fork, string runtime, Catalog catalog,
            IEnumerable<WorkshopMod> mods, out string message, out Dictionary<string, string> aliases)
        {
            message = null;
            aliases = new Dictionary<string, string>(StringComparer.Ordinal);
            var selected = mods.SelectMany(mod => mod.ItemSources.OrderBy(file => file.Key, Paths))
                .GroupBy(file => file.Key, Paths).Select(group => group.Last()).ToArray();
            string baker = Path.Combine(fork, "pzrbak.exe");
            string layout = Path.Combine(runtime, "layout.txt");
            string build = File.Exists(layout) ? File.ReadAllText(layout).Trim() : "";
            bool mergeDefinitions = build == "5ac21e1a8";
            bool includeText = mergeDefinitions || build == "c7d4c2dc2" || build == "1b6561cfb" || build == "a56fb6516" || build == "d4f04ee7b" || build == "8e26fe268";
            string town = Path.Combine(fork, @"data\town\catalog.twnc.cbor");
            string stock = catalog.StockFolders().Select(folder => Path.Combine(folder, "media"))
                .FirstOrDefault(folder => Directory.Exists(Path.Combine(folder, Generated)));
            string stage = null;
            string log = null;
            bool stageCreated = false;
            try
            {
                var definitions = selected.Where(file => IsScript(file.Key) && Definition.IsMatch(File.ReadAllText(file.Value)))
                    .ToArray();
                if (definitions.Length == 0)
                {
                    if (!includeText || stock == null)
                        return new string[0];
                    string[] stockOrder;
                    var scripts = CollectInput(stock, selected, definitions, out stockOrder);
                    return ItemTextRows(scripts, stockOrder, Path.Combine(fork, "data", Items), aliases);
                }
                if (stock == null || !File.Exists(baker) || !File.Exists(town))
                {
                    message = "Item conversion needs stock Project Zomboid, pzrbak.exe, and the fork's baked town catalog.";
                    // Stock guns still need their ammo, box and magazine declarations
                    // when a selected mod's new items cannot be converted.
                    if (includeText && stock != null && File.Exists(Path.Combine(fork, "data", Items)))
                    {
                        var empty = new KeyValuePair<string, string>[0];
                        string[] stockOrder;
                        var scripts = CollectInput(stock, empty, empty, out stockOrder);
                        return ItemTextRows(scripts, stockOrder, Path.Combine(fork, "data", Items), aliases);
                    }
                    return new string[0];
                }

                var modList = mods as WorkshopMod[] ?? mods.ToArray();
                var ammoRegistry = CollectAmmoRegistry(modList);
                var declarations = definitions.SelectMany(file => DeclaredItems(File.ReadAllText(file.Value))).ToArray();
                var nativeAliases = Aliases(declarations, NativeNames(Path.Combine(fork, "data", Items)));
                var metadata = mergeDefinitions ? definitions.OrderBy(file => ScriptPriority(file.Key)).ThenBy(file => file.Key, Paths)
                    .SelectMany(file => DeclaredItems(File.ReadAllText(file.Value))).ToArray() : declarations;
                var artwork = LooseIcons(selected, metadata, nativeAliases);
                string[] orderedScripts;
                var input = CollectInput(stock, selected, definitions, out orderedScripts);
                string[] mergeOrder = mergeDefinitions ? orderedScripts : null;
                string key = Fingerprint(input, baker, town, nativeAliases, mergeOrder, ammoRegistry);
                string cache = Path.Combine(runtime, "baked", key);
                if (BakeCache.Complete(cache, Items, Icons))
                {
                    message = "Reused the baked item registry and icon atlas for this selection.";
                    string iconMessage;
                    string prepared = ItemIcons.AddLooseIcons(Path.Combine(runtime, "baked"), key, Items, Icons,
                        artwork, out iconMessage);
                    var rows = Rows(prepared, key, cache, metadata, nativeAliases, mergeDefinitions);
                    message += iconMessage;
                    aliases = nativeAliases;
                    return includeText ? rows.Concat(ItemTextRows(input, orderedScripts, Path.Combine(cache, Items), nativeAliases))
                        .ToArray() : rows;
                }

                string nonce = Guid.NewGuid().ToString("N").Substring(0, 8);
                stage = Path.Combine(fork, ".pzi-" + nonce);
                string media = Path.Combine(stage, "media");
                string output = Path.Combine(stage, "output");
                Directory.CreateDirectory(Path.Combine(runtime, "baked"));
                log = Path.Combine(runtime, "baked", "items-" + nonce + ".log");
                var volume = new DriveInfo(Path.GetPathRoot(stage));
                if (input.Values.Sum(file => new FileInfo(file).Length) + 64L * 1024 * 1024 >= volume.AvailableFreeSpace)
                    throw new IOException("The fork's volume has too little free space for the selected item inputs.");
                if (Directory.Exists(stage))
                    throw new IOException("The generated item staging directory is already in use.");
                Directory.CreateDirectory(stage);
                stageCreated = true;
                var stageDirs = new HashSet<string>(Paths);
                foreach (var file in input)
                    stageDirs.Add(Path.GetDirectoryName(Path.Combine(media, file.Key)));
                foreach (string dir in stageDirs)
                    Directory.CreateDirectory(ForkInstall.FileSystemPath(dir));
                Parallel.ForEach(input, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(2, Environment.ProcessorCount) }, file =>
                {
                    string relKey = file.Key;
                    // Normalize lowercase item_*.png -> Item_*.png so pzrbak matches B42 mod icons (e.g. Guns of Marz).
                    string fn = Path.GetFileName(relKey);
                    if (fn != null && fn.StartsWith("item_", StringComparison.Ordinal) &&
                        relKey.StartsWith(@"textures\", StringComparison.OrdinalIgnoreCase) &&
                        relKey.EndsWith(".png", StringComparison.OrdinalIgnoreCase))
                    {
                        relKey = Path.Combine(Path.GetDirectoryName(relKey) ?? "", "I" + fn.Substring(1));
                    }
                    string dst = Path.Combine(media, relKey);
                    if (relKey.EndsWith(".png", StringComparison.OrdinalIgnoreCase) ||
                        relKey.EndsWith(".x", StringComparison.OrdinalIgnoreCase) ||
                        relKey.EndsWith(".fbx", StringComparison.OrdinalIgnoreCase) ||
                        relKey.EndsWith(".glb", StringComparison.OrdinalIgnoreCase))
                        CraftingBake.LinkOrCopy(file.Value, dst);
                    else
                        CraftingBake.Copy(file.Value, dst);
                });
                string stagedTown = Path.Combine(output, @"town\catalog.twnc.cbor");
                CraftingBake.Copy(town, stagedTown);
                var stagedInput = input.ToDictionary(file => file.Key, file => Path.Combine(media, file.Key), Paths);
                var workshopFiles = new HashSet<string>(selected.Where(file => IsScript(file.Key))
                    .Select(file => file.Value), Paths);
                var aliasesIn = input.Where(file => workshopFiles.Contains(file.Value)).Select(file => file.Key).ToArray();
                foreach (string relative in aliasesIn)
                {
                    if (nativeAliases.Count > 0)
                        RewriteAliases(stagedInput[relative], nativeAliases);
                    if (ammoRegistry.Count > 0)
                        RewriteAmmoTypes(stagedInput[relative], ammoRegistry);
                }
                CraftingBake.Bake(baker, fork, media, output, log, "-domain:items -skip:town", 420000);
                if (!HasOutput(output))
                    throw new IOException("The items bake did not produce the registry and atlas together.");

                string table = Path.Combine(output, Items);
                WriteNativeAccessories(table, declarations, nativeAliases);
                PatchMagazineAmmo(table, input, orderedScripts, nativeAliases, ammoRegistry);
                int merged = 0;
                if (mergeDefinitions)
                {
                    string[] legacyRows = File.ReadAllLines(table);
                    foreach (string relative in mergeOrder.Except(aliasesIn, Paths))
                    {
                        if (nativeAliases.Count > 0)
                            RewriteAliases(stagedInput[relative], nativeAliases);
                        if (ammoRegistry.Count > 0)
                            RewriteAmmoTypes(stagedInput[relative], ammoRegistry);
                    }
                    merged = MergeDefinitionBodies(mergeOrder.Select(file => stagedInput[file]));
                    if (merged > 0)
                    {
                        CraftingBake.Bake(baker, fork, media, output, log, "-domain:items -skip:town -force:items", 420000);
                        WriteNativeAccessories(table, metadata, nativeAliases);
                        PatchMagazineAmmo(table, input, orderedScripts, nativeAliases, ammoRegistry);
                        File.AppendAllText(log, "Preserved " + PreserveDefinitionSlots(table, legacyRows)
                            .ToString(CultureInfo.InvariantCulture) + " existing native item slots.\r\n");
                    }
                }

                // Best-effort world_items bake: produces weapons.imsh.cbor (firearm combat definitions + 3D weapon
                // meshes for hands & back), world_models.wmdl.cbor, and bag_models.zmsh.cbor (3D backpacks).
                var publishedFiles = new List<string> { Items, Icons, "bake.log" };
                try
                {
                    TranslateModItemModels(media, selected, log);
                    AppendModWeaponsAndModels(media, selected, nativeAliases, ammoRegistry, log);
                    string stockCrafting = Path.Combine(fork, @"data\crafting");
                    if (Directory.Exists(stockCrafting))
                    {
                        string outCrafting = Path.Combine(output, "crafting");
                        Directory.CreateDirectory(outCrafting);
                        foreach (string cf in Directory.GetFiles(stockCrafting, "*", SearchOption.AllDirectories))
                        {
                            string rel = cf.Substring(stockCrafting.Length + 1);
                            string dst = Path.Combine(outCrafting, rel);
                            Directory.CreateDirectory(Path.GetDirectoryName(dst));
                            CraftingBake.LinkOrCopy(cf, dst);
                        }
                    }
                    CraftingBake.Bake(baker, fork, media, output, log, "-domain:world_items -skip:town,crafting -force:world_items", 420000);
                    string weaponsOut = Path.Combine(output, WeaponsMesh);
                    if (File.Exists(weaponsOut))
                        PatchWeaponsAmmoItems(weaponsOut, input, orderedScripts, nativeAliases, ammoRegistry, log);
                    foreach (string extra in new[] { WeaponsMesh, WorldModels, BagModels })
                    {
                        if (File.Exists(Path.Combine(output, extra)))
                            publishedFiles.Add(extra);
                    }
                }
                catch (Exception wiErr)
                {
                    try { File.AppendAllText(log, "world_items (best-effort): " + wiErr.Message + "\r\n"); } catch { }
                }

                // Re-apply native accessories and magazine ammo patches after world_items (which refreshes items.txt).
                WriteNativeAccessories(table, mergeDefinitions ? metadata : declarations, nativeAliases);
                PatchMagazineAmmo(table, input, orderedScripts, nativeAliases, ammoRegistry);

                CraftingBake.Copy(log, Path.Combine(output, "bake.log"));
                BakeCache.Publish(output, cache, publishedFiles.ToArray());
                message = "The fork's baker produced an item registry and icon atlas for the selection.";
                if (merged > 0)
                    message += " Combined " + merged.ToString(CultureInfo.InvariantCulture) + " item definitions with overrides.";
                string additional;
                string finalKey = ItemIcons.AddLooseIcons(Path.Combine(runtime, "baked"), key, Items, Icons,
                    artwork, out additional);
                var resultRows = Rows(finalKey, key, cache, metadata, nativeAliases, mergeDefinitions);
                message += additional;
                aliases = nativeAliases;
                return includeText ? resultRows.Concat(ItemTextRows(input, orderedScripts, Path.Combine(cache, Items), nativeAliases))
                    .ToArray() : resultRows;
            }
            catch (Exception error)
            {
                if (!(error is IOException || error is UnauthorizedAccessException ||
                    error is System.ComponentModel.Win32Exception || error is TimeoutException))
                    throw;
                message = "Item conversion failed. " + error.Message + (log != null ? " Bake log " + log : "");
                return new string[0];
            }
            finally
            {
                if (stageCreated && Directory.Exists(stage))
                {
                    try { Directory.Delete(stage, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        private static bool IsScript(string path)
        {
            return path.StartsWith(@"media\scripts\", StringComparison.OrdinalIgnoreCase) &&
                path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase);
        }

        private static int ScriptPriority(string path)
        {
            return Path.GetFileName(path).StartsWith("template_", StringComparison.OrdinalIgnoreCase) ? 0 : 1;
        }

        private static Dictionary<string, string> CollectInput(string stock, KeyValuePair<string, string>[] selected,
            KeyValuePair<string, string>[] definitions, out string[] orderedScripts)
        {
            var input = new Dictionary<string, string>(Paths);
            foreach (string folder in StockInputs)
            {
                string path = Path.Combine(stock, folder);
                if (!Directory.Exists(path))
                    continue;
                foreach (string source in Directory.EnumerateFiles(path, "*", SearchOption.AllDirectories))
                    input[source.Substring(stock.Length + 1)] = source;
            }
            var stockScripts = input.Keys.Where(path => path.StartsWith(Generated, StringComparison.OrdinalIgnoreCase) &&
                path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
                .OrderBy(ScriptPriority).ThenBy(path => path, Paths).ToArray();
            var scriptPaths = new List<KeyValuePair<string, string>>();
            foreach (var file in selected)
                input[file.Key.Substring(@"media\".Length)] = file.Value;
            int index = 0;
            foreach (var definition in definitions)
            {
                if (definition.Key.StartsWith(@"media\" + Generated, StringComparison.OrdinalIgnoreCase))
                {
                    scriptPaths.Add(new KeyValuePair<string, string>(definition.Key, definition.Key.Substring(@"media\".Length)));
                    continue;
                }
                // The item baker reads declarations in the generated item directory.
                string path = Generated + "zz_workshop_" + (index++).ToString("D5", CultureInfo.InvariantCulture) + ".txt";
                input.Add(path, definition.Value);
                scriptPaths.Add(new KeyValuePair<string, string>(definition.Key, path));
            }
            orderedScripts = stockScripts.Concat(scriptPaths.OrderBy(file => ScriptPriority(file.Key))
                .ThenBy(file => file.Key, Paths).Select(file => file.Value)).Distinct(Paths).ToArray();
            return input;
        }

        private static string Fingerprint(Dictionary<string, string> input, string baker, string town,
            Dictionary<string, string> aliases, string[] mergeOrder, Dictionary<string, string> ammoRegistry)
        {
            using (var total = SHA256.Create())
            using (var file = SHA256.Create())
            using (var checksum = new CryptoStream(Stream.Null, total, CryptoStreamMode.Write))
            {
                using (var record = new BinaryWriter(checksum, Encoding.UTF8, true))
                {
                    record.Write("items-v6-weapons-imsh-ammo");
                    if (ammoRegistry != null)
                    {
                        foreach (var kv in ammoRegistry.OrderBy(k => k.Key, StringComparer.OrdinalIgnoreCase))
                        {
                            record.Write(kv.Key);
                            record.Write(kv.Value);
                        }
                    }
                    record.Write(mergeOrder == null ? "PZRE-items-5" : "PZRE-items-6");
                    if (mergeOrder != null)
                    {
                        record.Write(mergeOrder.Length);
                        foreach (string path in mergeOrder)
                            record.Write(path);
                    }
                    foreach (string dependency in new[] { baker, town })
                    {
                        var info = new FileInfo(ForkInstall.FileSystemPath(dependency));
                        record.Write(info.Exists ? info.Length : -1L);
                        record.Write(info.Exists ? info.LastWriteTimeUtc.Ticks : 0L);
                    }
                    foreach (var entry in input.OrderBy(pair => pair.Key, Paths))
                    {
                        record.Write(entry.Key);
                        var info = new FileInfo(ForkInstall.FileSystemPath(entry.Value));
                        record.Write(info.Exists ? info.Length : -1L);
                        record.Write(info.Exists ? info.LastWriteTimeUtc.Ticks : 0L);
                    }
                    foreach (var alias in aliases.OrderBy(row => row.Key, StringComparer.Ordinal))
                    {
                        record.Write(alias.Key);
                        record.Write(alias.Value);
                    }
                }
                checksum.FlushFinalBlock();
                return "items-" + BitConverter.ToString(total.Hash).Replace("-", "").ToLowerInvariant();
            }
        }

        private static bool HasOutput(string path)
        {
            return File.Exists(Path.Combine(path, Items)) && File.Exists(Path.Combine(path, Icons));
        }

        private static Match[] ItemTokens(string source)
        {
            return ScriptToken.Matches(source).Cast<Match>().Where(token => token.Value[0] != '/').ToArray();
        }

        // Carry declared model metadata only. Model files are separate from item
        // declarations and must never be passed to the fork's item baker.
        internal static IEnumerable<string> ModelRows(IEnumerable<WorkshopMod> mods)
        {
            var files = mods.SelectMany(mod => mod.ItemSources.OrderBy(file => file.Key, Paths))
                .Where(file => IsScript(file.Key)).GroupBy(file => file.Key, Paths).Select(group => group.Last());
            foreach (var file in files)
            {
                string source = File.ReadAllText(file.Value);
                if (source.IndexOf("model", StringComparison.OrdinalIgnoreCase) < 0) continue;
                var tokens = ItemTokens(source);
                string module = null, name = null;
                int depth = 0, start = 0;
                for (int i = 0; i < tokens.Length; ++i)
                {
                    string token = tokens[i].Value;
                    if (i + 2 < tokens.Length && tokens[i + 2].Value == "{")
                    {
                        if (depth == 0 && Paths.Equals(token, "module")) module = tokens[i + 1].Value;
                        if (depth == 1 && module != null && Paths.Equals(token, "model"))
                        {
                            name = module + "." + tokens[i + 1].Value;
                            start = tokens[i + 2].Index + 1;
                        }
                    }
                    if (token == "{") ++depth;
                    if (token != "}") continue;
                    if (--depth == 1 && name != null)
                    {
                        string body = source.Substring(start, tokens[i].Index - start);
                        body = Regex.Replace(body, @"/\*[\s\S]*?\*/|//[^\r\n]*", " ");
                        if (name.IndexOfAny(new[] { '\t', '\r', '\n' }) < 0)
                            yield return "model-script\t" + name + "\t" + body.Replace('\t', ' ').Replace('\r', ' ').Replace('\n', ' ').Trim();
                        name = null;
                    }
                    if (depth == 0) module = null;
                }
            }
        }

        private static IEnumerable<Declaration> DeclaredItems(string source, Match[] tokens = null, bool readWardrobe = false,
            bool readText = false)
        {
            tokens = tokens ?? ItemTokens(source);
            int depth = 0;
            string module = null;
            Declaration item = null;
            for (int i = 0; i < tokens.Length; ++i)
            {
                string token = tokens[i].Value;
                if (i + 2 < tokens.Length && tokens[i + 2].Value == "{")
                {
                    if (depth == 0 && token == "module")
                        module = tokens[i + 1].Value;
                    if (depth == 1 && module != null && token == "item")
                    {
                        string name = tokens[i + 1].Value;
                        item = new Declaration { Module = module, Name = tokens[i + 1], Start = tokens[i].Index,
                            BodyStart = tokens[i + 2].Index + 1 };
                        if (module == "EchoesOfHumanity" && (name == "Silencer" || name == "MetalPipeSilencer"))
                            item.Accessory = new Dictionary<string, string>(StringComparer.Ordinal);
                    }
                }
                if (depth == 2 && item != null && token == "Icon" && i + 1 < tokens.Length)
                    item.Icon = tokens[i + 1].Value.Trim('"');
                if (readWardrobe && depth == 2 && item != null)
                {
                    var field = WardrobeField.Match(source, tokens[i].Index);
                    switch (field.Groups[1].Value)
                    {
                        case "ClothingItem": item.ClothingItem = field.Groups[2].Value; break;
                        case "BodyLocation": item.BodyLocation = field.Groups[2]; break;
                        case "CanBeEquipped": item.EquippedLocation = field.Groups[2]; break;
                    }
                }
                if (readText && depth == 2 && item != null && ItemMetadata.Contains(token))
                {
                    var field = ItemTextField.Match(source, tokens[i].Index);
                    if (field.Success)
                    {
                        if (item.Text == null)
                            item.Text = new Dictionary<string, string>(StringComparer.Ordinal);
                        string key = field.Groups[1].Value.ToLowerInvariant();
                        string value = field.Groups[2].Value.Trim().Trim('"');
                        if (key == "modelweaponpart")
                        {
                            if (item.ModelParts == null) item.ModelParts = new List<string>();
                            item.ModelParts.Add(value.Replace('\t', ' '));
                        }
                        else item.Text[key] = value;
                    }
                }
                if (depth == 2 && item != null && item.Accessory != null)
                {
                    var field = AccessoryField.Match(source, tokens[i].Index);
                    if (field.Success)
                        item.Accessory[field.Groups[1].Value] = field.Groups[2].Value.Trim().Trim('"');
                }
                if (depth == 2 && item != null && token == "Tags")
                {
                    var tags = Tags.Match(source, tokens[i].Index);
                    if (tags.Success)
                        item.Tags = tags.Groups[1].Value.Trim().Trim('"').Split(';')
                            .Select(tag => tag.Trim().ToLowerInvariant())
                            .Where(tag => tag.Length > 0 && tag.IndexOfAny(new[] { '\t', '\r', '\n' }) < 0)
                            .Select(tag => tag.Contains(":") ? tag : "base:" + tag).ToArray();
                }
                if (token == "{")
                    ++depth;
                else if (token == "}")
                {
                    if (--depth == 1 && item != null)
                    {
                        item.BodyEnd = tokens[i].Index;
                        yield return item;
                        item = null;
                    }
                    if (depth <= 0)
                    {
                        depth = 0;
                        module = null;
                    }
                }
            }
        }

        internal static void StageClothingLocations(string path, HashSet<string> clothing,
            Dictionary<string, string> locations)
        {
            string source = File.ReadAllText(path);
            var edits = new List<Group>();
            foreach (var item in DeclaredItems(source, readWardrobe: true))
            {
                var slot = item.BodyLocation ?? item.EquippedLocation;
                if (item.ClothingItem == null || !clothing.Contains(item.ClothingItem) || slot == null)
                    continue;
                string name = slot.Value.ToLowerInvariant();
                int colon = name.IndexOf(':');
                if (colon <= 0 || colon == name.Length - 1 || name.IndexOf(':', colon + 1) >= 0 ||
                    name.StartsWith("base:", StringComparison.Ordinal))
                    continue;
                locations[item.ClothingItem] = name;
                edits.Add(slot);
            }
            if (edits.Count == 0)
                return;

            // The native baker only knows stock slots. Restore the authored IDs in the output archive.
            var staged = new StringBuilder(source);
            foreach (var slot in edits.OrderByDescending(slot => slot.Index))
                staged.Remove(slot.Index, slot.Length).Insert(slot.Index, "base:bodycostume");
            File.WriteAllText(path, staged.ToString(), new UTF8Encoding(false));
        }

        private static Dictionary<string, string> LooseIcons(KeyValuePair<string, string>[] files,
            Declaration[] declarations, Dictionary<string, string> aliases)
        {
            var assets = files.Where(file => file.Key.StartsWith(@"media\textures\", StringComparison.OrdinalIgnoreCase) &&
                file.Key.EndsWith(".png", StringComparison.OrdinalIgnoreCase)).ToDictionary(file => file.Key, file => file.Value, Paths);
            var icons = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (var item in declarations)
            {
                if (string.IsNullOrWhiteSpace(item.Icon))
                    continue;
                string key = (item.Icon.StartsWith("Item_", StringComparison.OrdinalIgnoreCase) ? item.Icon : "Item_" + item.Icon)
                    + ".png";
                string source;
                if (!assets.TryGetValue(Path.Combine(@"media\textures", key), out source))
                    continue;
                string name;
                if (!aliases.TryGetValue(item.FullName, out name))
                    name = item.Name.Value;
                icons[name] = source;
            }
            return icons;
        }

        private static Dictionary<string, string> Aliases(Declaration[] declarations, IEnumerable<string> stockNames)
        {
            var stock = new HashSet<string>(stockNames, StringComparer.Ordinal);
            var used = new HashSet<string>(stock, StringComparer.Ordinal);
            used.UnionWith(declarations.Select(item => item.Name.Value));
            var aliases = new Dictionary<string, string>(StringComparer.Ordinal);
            using (var hash = SHA256.Create())
            foreach (var group in declarations.GroupBy(item => item.Name.Value, StringComparer.Ordinal))
            {
                var items = group.GroupBy(item => item.FullName, StringComparer.Ordinal)
                    .Select(qualified => qualified.First()).ToArray();
                if (items.Length == 1 && !stock.Contains(group.Key))
                    continue;
                foreach (var item in items.Where(item => item.Module != "Base"))
                {
                    string digest = BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(item.FullName)))
                        .Replace("-", "");
                    string name = "PZRE_" + digest.Substring(0, 20);
                    for (int suffix = 1; !used.Add(name); ++suffix)
                        name = "PZRE_" + digest.Substring(0, 20) + "_" + suffix.ToString(CultureInfo.InvariantCulture);
                    aliases.Add(item.FullName, name);
                }
            }
            return aliases;
        }

        internal static void RewriteAliases(string path, Dictionary<string, string> aliases)
        {
            if (aliases.Count == 0 || !path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
                return;
            path = ForkInstall.FileSystemPath(path);
            string content = File.ReadAllText(path);
            var tokens = ItemTokens(content);
            var replacements = new SortedDictionary<int, KeyValuePair<Match, string>>();
            foreach (var item in DeclaredItems(content, tokens))
            {
                string alias;
                if (aliases.TryGetValue(item.FullName, out alias))
                    replacements[item.Name.Index] = new KeyValuePair<Match, string>(item.Name, alias);
            }
            foreach (Match token in tokens)
            {
                string alias;
                if (aliases.TryGetValue(token.Value, out alias))
                {
                    string qualified = token.Value.Substring(0, token.Value.LastIndexOf('.') + 1) + alias;
                    replacements[token.Index] = new KeyValuePair<Match, string>(token, qualified);
                }
            }
            if (replacements.Count == 0)
                return;
            var rewritten = new StringBuilder(content.Length);
            int start = 0;
            foreach (var replacement in replacements.Values)
            {
                rewritten.Append(content, start, replacement.Key.Index - start);
                rewritten.Append(replacement.Value);
                start = replacement.Key.Index + replacement.Key.Length;
            }
            rewritten.Append(content, start, content.Length - start);
            File.WriteAllText(path, rewritten.ToString(), new UTF8Encoding(false));
        }

        private static string NativeItemName(string fullType, Dictionary<string, string> aliases)
        {
            string name;
            return aliases.TryGetValue(fullType, out name) ? name : fullType.Substring(fullType.IndexOf('.') + 1);
        }

        private static string AccessoryValue(Declaration item, string field)
        {
            string value;
            return item.Accessory.TryGetValue(field, out value) ? value : null;
        }

        private static string NativeNumber(Declaration item, string field, float fallback)
        {
            float value;
            if (!float.TryParse(AccessoryValue(item, field), NumberStyles.Float, CultureInfo.InvariantCulture, out value) ||
                float.IsNaN(value) || float.IsInfinity(value))
                value = fallback;
            return value.ToString("R", CultureInfo.InvariantCulture);
        }

        private static void WriteNativeAccessories(string path, Declaration[] declarations, Dictionary<string, string> aliases)
        {
            var suppressors = declarations.Where(item => item.Accessory != null &&
                AccessoryValue(item, "ItemType") == "base:weaponpart" && AccessoryValue(item, "PartType") == "Suppressor")
                .GroupBy(item => item.FullName, StringComparer.Ordinal).Select(group => group.Last()).ToArray();
            if (suppressors.Length == 0)
                return;
            var rows = File.ReadAllLines(path).ToList();
            var names = new HashSet<string>(NativeNames(path), StringComparer.Ordinal);
            foreach (var item in suppressors)
            {
                string name = NativeItemName(item.FullName, aliases);
                string mountSpec = AccessoryValue(item, "MountOn");
                var mounts = (mountSpec ?? "").Split(';').Where(type => !string.IsNullOrWhiteSpace(type))
                    .Select(type => NativeItemName(type.Trim(), aliases)).Where(names.Contains)
                    .Distinct(StringComparer.Ordinal).ToArray();
                var rowIndex = rows.FindIndex(line => line.StartsWith(name + "\t", StringComparison.Ordinal));
                var row = rowIndex < 0 ? new List<string>() : rows[rowIndex].Split('\t').ToList();
                if (row.Count < 6 || row[1] != "weaponpart")
                {
                    string label = AccessoryValue(item, "DisplayName");
                    row = new List<string> { name, "weaponpart", "Weapon Part", NativeNumber(item, "Weight", 0f),
                        "0", string.IsNullOrEmpty(label) ? item.Name.Value : label.Replace('\t', ' ') };
                }
                row.RemoveAll(field => field.StartsWith("wpart=", StringComparison.Ordinal) ||
                    field.StartsWith("wpart_on=", StringComparison.Ordinal));
                // Only the derived native rows use the fork part enum. The source keeps Echoes' own slot.
                row.Add("wpart=Canon;1;0,0,0,0," + NativeNumber(item, "RecoilDelayModifier", 0f) +
                    ",0,0,0," + NativeNumber(item, "WeightModifier", 0f));
                row.Add("wpart_on=" + string.Join(",", mounts));
                if (rowIndex < 0) rows.Add(string.Join("\t", row));
                else rows[rowIndex] = string.Join("\t", row);
            }
            var light = rows.FindIndex(line => line.StartsWith("GunLight\tweaponpart\t", StringComparison.Ordinal));
            if (light >= 0 && !rows[light].Contains("\tuses="))
                rows[light] += "\tuses=1000";
            File.WriteAllLines(path, rows, new UTF8Encoding(false));
        }

        private static IEnumerable<string> NativeNames(string path)
        {
            foreach (string line in File.ReadLines(path))
            {
                int separator = line.IndexOf('\t');
                if (separator > 0 && line[0] != '#')
                    yield return line.Substring(0, separator);
            }
        }

        private static Dictionary<string, string> CollectAmmoRegistry(WorkshopMod[] mods)
        {
            var map = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            if (mods == null) return map;
            foreach (var mod in mods)
            {
                foreach (string layer in new[] { "common", mod.ContentVersion, "" })
                {
                    if (layer == null) continue;
                    string reg = string.IsNullOrEmpty(layer)
                        ? Path.Combine(mod.Folder, "media", "registries.lua")
                        : Path.Combine(mod.Folder, layer, "media", "registries.lua");
                    if (!File.Exists(reg)) continue;
                    try
                    {
                        string txt = File.ReadAllText(reg, Encoding.UTF8);
                        foreach (Match m in AmmoTypeRegisterRx.Matches(txt))
                        {
                            string regId = m.Groups[1].Value.Trim();
                            string fullItem = m.Groups[2].Value.Trim();
                            int dot = fullItem.LastIndexOf('.');
                            string shortItem = dot >= 0 ? fullItem.Substring(dot + 1) : fullItem;
                            if (regId.Length > 0 && shortItem.Length > 0)
                                map[regId] = shortItem;
                        }
                    }
                    catch { }
                }
            }
            return map;
        }

        private static void RewriteAmmoTypes(string path, Dictionary<string, string> ammoRegistry)
        {
            if (ammoRegistry == null || ammoRegistry.Count == 0 || !File.Exists(path)) return;
            string text = File.ReadAllText(path, Encoding.UTF8);
            if (text.IndexOf("AmmoType", StringComparison.OrdinalIgnoreCase) < 0) return;
            bool changed = false;
            string rewritten = AmmoTypeFieldRx.Replace(text, m =>
            {
                string regId = m.Groups[2].Value.Trim();
                string item;
                if (ammoRegistry.TryGetValue(regId, out item))
                {
                    changed = true;
                    return m.Groups[1].Value + item + m.Groups[3].Value;
                }
                return m.Value;
            });
            if (changed)
                File.WriteAllText(path, rewritten, new UTF8Encoding(false));
        }

        private static void TranslateModItemModels(string media, KeyValuePair<string, string>[] selected, string log)
        {
            var models = selected.Where(f => f.Key.StartsWith(@"media\models_X\", StringComparison.OrdinalIgnoreCase))
                .Select(f => new KeyValuePair<string, string>(f.Key.Substring(@"media\".Length), f.Value))
                .ToArray();
            if (models.Length == 0) return;
            var notes = new StringBuilder();
            var gate = new object();
            int translated = 0, refused = 0;
            var opts = new ParallelOptions { MaxDegreeOfParallelism = Math.Max(2, Environment.ProcessorCount) };
            Parallel.ForEach(models, opts, entry =>
            {
                string staged = Path.Combine(media, entry.Key);
                if (!File.Exists(staged)) return;
                if (entry.Key.EndsWith(".x", StringComparison.OrdinalIgnoreCase))
                {
                    byte[] raw = File.ReadAllBytes(staged);
                    string problem;
                    byte[] text = ModelTranslate.XForFork(raw, out problem);
                    if (text != null)
                    {
                        if (!ReferenceEquals(text, raw))
                        {
                            File.WriteAllBytes(staged, text);
                            System.Threading.Interlocked.Increment(ref translated);
                        }
                    }
                    else
                    {
                        System.Threading.Interlocked.Increment(ref refused);
                        lock (gate) notes.Append("item-model: ").Append(entry.Value).Append(": ").Append(problem).Append("\r\n");
                        try { File.Delete(staged); } catch { }
                    }
                }
                else if (entry.Key.EndsWith(".fbx", StringComparison.OrdinalIgnoreCase))
                {
                    string target = staged.Substring(0, staged.Length - 4) + ".x";
                    string problem;
                    byte[] text = ModelTranslate.FbxToX(File.ReadAllBytes(staged), null, out problem);
                    if (text != null)
                    {
                        File.WriteAllBytes(target, text);
                        System.Threading.Interlocked.Increment(ref translated);
                    }
                    else
                    {
                        System.Threading.Interlocked.Increment(ref refused);
                        lock (gate) notes.Append("item-model: ").Append(entry.Value).Append(": ").Append(problem).Append("\r\n");
                    }
                }
                else if (entry.Key.EndsWith(".glb", StringComparison.OrdinalIgnoreCase))
                {
                    string target = staged.Substring(0, staged.Length - 4) + ".x";
                    string problem;
                    byte[] text = GlbTranslate.GlbToX(File.ReadAllBytes(staged), out problem);
                    if (text != null)
                    {
                        File.WriteAllBytes(target, text);
                        System.Threading.Interlocked.Increment(ref translated);
                    }
                    else
                    {
                        System.Threading.Interlocked.Increment(ref refused);
                        lock (gate) notes.Append("item-model: ").Append(entry.Value).Append(": ").Append(problem).Append("\r\n");
                    }
                }
            });
            try
            {
                File.AppendAllText(log, "world_items models translated=" + translated + " refused=" + refused + "\r\n" + notes);
            }
            catch { }
        }

        private static readonly Regex StripModRefRx = new Regex(
            @"(?m)(^[ \t]*(?:WeaponSprite|MagazineType|AmmoBox|StaticModel|WorldStaticModel)[ \t]*=[ \t]*)[A-Za-z0-9_]+\.([A-Za-z0-9_.\-]+)([ \t]*[,}\r\n])",
            RegexOptions.CultureInvariant | RegexOptions.IgnoreCase);

        private static void AppendModWeaponsAndModels(string media, KeyValuePair<string, string>[] selected,
            Dictionary<string, string> aliases, Dictionary<string, string> ammoRegistry, string log)
        {
            string weaponTxt = Path.Combine(media, @"scripts\generated\items\weapon.txt");
            string modelsWeaponsTxt = Path.Combine(media, @"scripts\generated\models_weapons.txt");
            if (!File.Exists(weaponTxt) || !File.Exists(modelsWeaponsTxt)) return;

            var existingWeapons = new HashSet<string>(
                DeclaredItems(File.ReadAllText(weaponTxt, Encoding.UTF8)).Select(d => d.Name.Value),
                StringComparer.OrdinalIgnoreCase);
            var existingModels = new HashSet<string>(
                Regex.Matches(File.ReadAllText(modelsWeaponsTxt, Encoding.UTF8), @"(?m)^\s*model\s+([A-Za-z0-9_.\-]+)")
                    .Cast<Match>().Select(m => m.Groups[1].Value),
                StringComparer.OrdinalIgnoreCase);

            var weaponBlocks = new StringBuilder();
            var modelBlocks = new StringBuilder();
            int addedWeapons = 0, addedModels = 0;

            foreach (var entry in selected.Where(f => IsScript(f.Key)))
            {
                string src;
                try { src = File.ReadAllText(entry.Value, Encoding.UTF8); }
                catch { continue; }

                // Extract weapon item blocks (ItemType = base:weapon or Type = Weapon)
                if (src.IndexOf("item", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    foreach (var d in DeclaredItems(src, readText: true))
                    {
                        string body = src.Substring(d.BodyStart, d.BodyEnd - d.BodyStart);
                        bool isWeapon = Regex.IsMatch(body, @"(?mi)^\s*(?:ItemType\s*=\s*base:weapon|Type\s*=\s*Weapon)\b");
                        if (!isWeapon) continue;
                        string nativeName;
                        if (!aliases.TryGetValue(d.FullName, out nativeName))
                            nativeName = d.Name.Value;
                        if (!existingWeapons.Add(nativeName)) continue;

                        string cleanBody = StripModRefRx.Replace(body, "$1$2$3");
                        if (ammoRegistry != null && ammoRegistry.Count > 0)
                        {
                            cleanBody = AmmoTypeFieldRx.Replace(cleanBody, m =>
                            {
                                string resolved;
                                return ammoRegistry.TryGetValue(m.Groups[2].Value.Trim(), out resolved)
                                    ? m.Groups[1].Value + resolved + m.Groups[3].Value
                                    : m.Value;
                            });
                        }
                        weaponBlocks.Append("\r\n    item ").Append(nativeName).Append("\r\n    {").Append(cleanBody).Append("}\r\n");
                        addedWeapons++;
                    }
                }

                // Extract model blocks for weapons.imsh.cbor / world_models.wmdl.cbor
                if (src.IndexOf("model", StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    foreach (Match mm in Regex.Matches(src, @"(?m)^[ \t]*model[ \t]+([A-Za-z0-9_.\-]+)[ \t\r\n]*\{"))
                    {
                        string mName = mm.Groups[1].Value.Trim();
                        int dot = mName.LastIndexOf('.');
                        if (dot >= 0) mName = mName.Substring(dot + 1);
                        if (!existingModels.Add(mName)) continue;
                        int open = mm.Index + mm.Length - 1;
                        int depth = 1, pos = open + 1;
                        while (pos < src.Length && depth > 0)
                        {
                            char c = src[pos++];
                            if (c == '{') depth++;
                            else if (c == '}') depth--;
                        }
                        if (depth == 0)
                        {
                            string mBody = src.Substring(open, pos - open);
                            // pzrbak does not understand PZ's mesh = path|SubMeshName syntax; strip |SubMeshName so it loads path.x.
                            mBody = Regex.Replace(mBody, @"(?mi)(^\s*mesh\s*=\s*[^|\r\n,}]+)\|[^,\r\n}]+", "$1");
                            modelBlocks.Append("\r\n    model ").Append(mName).Append("\r\n    ").Append(mBody).Append("\r\n");
                            addedModels++;
                        }
                    }
                }
            }

            if (addedWeapons > 0)
            {
                string txt = File.ReadAllText(weaponTxt, Encoding.UTF8);
                int close = txt.LastIndexOf('}');
                if (close > 0)
                    File.WriteAllText(weaponTxt, txt.Insert(close, weaponBlocks.ToString()), new UTF8Encoding(false));
            }
            if (addedModels > 0)
            {
                string txt = File.ReadAllText(modelsWeaponsTxt, Encoding.UTF8);
                int close = txt.LastIndexOf('}');
                if (close > 0)
                    File.WriteAllText(modelsWeaponsTxt, txt.Insert(close, modelBlocks.ToString()), new UTF8Encoding(false));
            }
            try { File.AppendAllText(log, "world_items staged modWeapons=" + addedWeapons + " modModels=" + addedModels + "\r\n"); } catch { }
        }

        private static Dictionary<string, string> BuildItemAmmoMap(Dictionary<string, string> input, string[] scripts,
            Dictionary<string, string> aliases, Dictionary<string, string> ammoRegistry)
        {
            var result = new Dictionary<string, string>(StringComparer.Ordinal);
            if (ammoRegistry == null || ammoRegistry.Count == 0) return result;
            foreach (string script in scripts)
            {
                string src;
                try { src = File.ReadAllText(input[script], Encoding.UTF8); }
                catch { continue; }
                if (src.IndexOf("AmmoType", StringComparison.OrdinalIgnoreCase) < 0) continue;
                foreach (var d in DeclaredItems(src, readText: true))
                {
                    if (d.Text == null) continue;
                    string rawAmmo;
                    if (!d.Text.TryGetValue("ammotype", out rawAmmo) || string.IsNullOrEmpty(rawAmmo)) continue;
                    string resolved;
                    if (!ammoRegistry.TryGetValue(rawAmmo.Trim(), out resolved)) continue;
                    string name;
                    if (!aliases.TryGetValue(d.FullName, out name)) name = d.Name.Value;
                    result[name] = resolved;
                }
            }
            return result;
        }

        private static void PatchMagazineAmmo(string itemsTablePath, Dictionary<string, string> input, string[] scripts,
            Dictionary<string, string> aliases, Dictionary<string, string> ammoRegistry)
        {
            if (!File.Exists(itemsTablePath) || ammoRegistry == null || ammoRegistry.Count == 0) return;
            var itemAmmo = BuildItemAmmoMap(input, scripts, aliases, ammoRegistry);
            if (itemAmmo.Count == 0) return;
            var lines = File.ReadAllLines(itemsTablePath, Encoding.UTF8);
            bool changed = false;
            for (int i = 0; i < lines.Length; i++)
            {
                int tab = lines[i].IndexOf('\t');
                if (tab <= 0) continue;
                string name = lines[i].Substring(0, tab);
                string ammo;
                if (!itemAmmo.TryGetValue(name, out ammo)) continue;
                int magIdx = lines[i].IndexOf("\tmag=;", StringComparison.Ordinal);
                if (magIdx >= 0)
                {
                    lines[i] = lines[i].Substring(0, magIdx) + "\tmag=" + ammo + ";" + lines[i].Substring(magIdx + 6);
                    changed = true;
                }
            }
            if (changed)
                File.WriteAllLines(itemsTablePath, lines, new UTF8Encoding(false));
        }

        private static void PatchWeaponsAmmoItems(string weaponsCborPath, Dictionary<string, string> input, string[] scripts,
            Dictionary<string, string> aliases, Dictionary<string, string> ammoRegistry, string log)
        {
            if (!File.Exists(weaponsCborPath) || ammoRegistry == null || ammoRegistry.Count == 0) return;
            var itemAmmo = BuildItemAmmoMap(input, scripts, aliases, ammoRegistry);
            if (itemAmmo.Count == 0) return;
            try
            {
                var pack = new TownPack(weaponsCborPath, "IMSH", 2);
                byte[] raw = pack.Read("weapons");
                if (raw == null || raw.Length == 0) return;
                string text = Encoding.UTF8.GetString(raw);
                var lines = text.Split('\n');
                bool changed = false;
                for (int i = 0; i < lines.Length; i++)
                {
                    string line = lines[i].TrimEnd('\r');
                    int sp = line.IndexOf(' ');
                    if (sp <= 0) continue;
                    string name = line.Substring(0, sp);
                    string ammo;
                    if (!itemAmmo.TryGetValue(name, out ammo)) continue;
                    int emptyIdx = line.IndexOf(" AmmoItem  ", StringComparison.Ordinal);
                    if (emptyIdx >= 0)
                    {
                        lines[i] = line.Substring(0, emptyIdx) + " AmmoItem " + ammo + " " + line.Substring(emptyIdx + " AmmoItem  ".Length);
                        changed = true;
                    }
                    else if (line.IndexOf(" AmmoItem ", StringComparison.Ordinal) < 0)
                    {
                        int rangedIdx = line.IndexOf(" Ranged ", StringComparison.Ordinal);
                        if (rangedIdx >= 0)
                        {
                            lines[i] = line.Insert(rangedIdx, " AmmoItem " + ammo);
                            changed = true;
                        }
                    }
                }
                if (changed)
                {
                    string tmp = weaponsCborPath + ".tmp";
                    pack.Write(tmp,
                        new Dictionary<string, byte[]>(StringComparer.Ordinal) { { "weapons", Encoding.UTF8.GetBytes(string.Join("\n", lines)) } },
                        new Dictionary<string, List<byte[]>>(StringComparer.Ordinal));
                    File.Copy(tmp, weaponsCborPath, true);
                    try { File.Delete(tmp); } catch { }
                }
            }
            catch (Exception ex)
            {
                try { File.AppendAllText(log, "PatchWeaponsAmmoItems: " + ex.Message + "\r\n"); } catch { }
            }
        }

        private static string[] Rows(string iconKey, string baseKey, string cache, Declaration[] declarations, Dictionary<string, string> aliases,
            bool merged)
        {
            var rows = new[] { Items, Icons }.Select(file => {
                string relative = file.Replace('\\', '/');
                return "asset\tdata/" + relative + "\tworkshop-bridge/runtime/baked/" + iconKey + "/" + relative;
            }).ToList();
            foreach (string extra in new[] { WeaponsMesh, WorldModels, BagModels })
            {
                if (File.Exists(Path.Combine(cache, extra)))
                {
                    string relative = extra.Replace('\\', '/');
                    rows.Add("asset\tdata/" + relative + "\tworkshop-bridge/runtime/baked/" + baseKey + "/" + relative);
                }
            }
            var baked = new HashSet<string>(NativeNames(Path.Combine(cache, Items)), StringComparer.Ordinal);
            foreach (var group in declarations.GroupBy(item => item.FullName, StringComparer.Ordinal))
            {
                var item = group.First();
                string name;
                if (!aliases.TryGetValue(item.FullName, out name))
                    name = item.Name.Value;
                if (!baked.Contains(name))
                {
                    rows.Add("item-unbaked\t" + item.FullName);
                    continue;
                }
                if (item.Module != "Base")
                    rows.Add("item-module\t" + name + "\t" + item.Module + "\t" + item.Name.Value);
                var tagList = merged ? group.Where(entry => entry.Tags != null).SelectMany(entry => entry.Tags)
                    .Distinct(StringComparer.Ordinal).ToArray() : group.Last().Tags;
                if (tagList != null && tagList.Length > 0)
                    rows.Add("item-tags\t" + name + "\t" + string.Join("\t", tagList));
            }
            return rows.ToArray();
        }

        private static string[] ItemTextRows(Dictionary<string, string> input, string[] scripts, string nativeItems,
            Dictionary<string, string> aliases)
        {
            var baked = new HashSet<string>(NativeNames(nativeItems), StringComparer.Ordinal);
            var fields = new SortedDictionary<string, SortedDictionary<string, string>>(StringComparer.Ordinal);
            foreach (string script in scripts)
            {
                string source = File.ReadAllText(input[script]);
                if (source.IndexOf("item", StringComparison.OrdinalIgnoreCase) < 0) continue;
                foreach (var declaration in DeclaredItems(source, readText: true))
                {
                    if (declaration.Text == null)
                        continue;
                    if (declaration.ModelParts != null)
                        declaration.Text["modelweaponpart"] = string.Join(";", declaration.ModelParts);
                    string name;
                    if (!aliases.TryGetValue(declaration.FullName, out name))
                        name = declaration.Name.Value;
                    if (!baked.Contains(name))
                        continue;
                    SortedDictionary<string, string> item;
                    if (!fields.TryGetValue(name, out item))
                        fields.Add(name, item = new SortedDictionary<string, string>(StringComparer.Ordinal));
                    foreach (var field in declaration.Text)
                        if (field.Value.IndexOfAny(new[] { '\t', '\r', '\n' }) < 0)
                            item[field.Key] = field.Value;
                }
            }
            return fields.SelectMany(item => item.Value.Where(field => field.Value.Length != 0)
                .Select(field => "item-text\t" + item.Key + "\t" + field.Key + "\t" + field.Value)).ToArray();
        }
    }
}
