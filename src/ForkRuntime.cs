using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;

namespace PzreWorkshopBridge
{
    internal sealed partial class ForkRuntime
    {
        private const string ExeName = "pz-workshop.exe";
        private const string DllName = "PzreWorkshopRuntime.dll";
        private const string ProfileHeader = "pzre-workshop-runtime\t1";
        private const string LaunchProfileVariable = "PZRE_WORKSHOP_PROFILE";
        private const int ReadLootCall = 0xb36f3;
        private const int ReadFile = 0x14ca90;
        private const int OpenZdf = 0x55c2c0;
        private const string De755Hash = "017bc034bd208473909a3c73446589cd948cf660d8c5cb4cf6406b44e4edc332";
        private const string Ef4Hash = "a1555d25cfcfb74b077e9b3689cb94f7a2881f3e5002b76314be9ab21e6ef8b0";
        private const string Deb8Hash = "89645e356a1194d9b4b8d95e310f8db3dc8ca2710cfaf4bda765ff3d7cc6b5ef";
        private const string FiveAcHash = "aa8d6861aaf6659c34bdf5c26d681c09ede5c63bb966036462c707c992906142";
        private const string F95Hash = "d6b2988f0f483e303fe592c7ee21723454e3300231d9a967cd5315069779c983";
        private const string D4Hash = "1cbdbc918d74e95fb015aec6c04b497b208e2271695d261f63f696b7a43bb678";
        private const string EightEHash = "96e2cd3e3966de92f11d9c9155b3210c0b2248c7c1ae49cf3172b029a87efe50";
        private const string B1Hash = "566428e4ff5e16352e67b98ee2e003d5ef9271a89eb44c3c20eb1482f09300e1";
        private const string C7Hash = "a8c6583fd2b19d11977f092ec195745d56d6f0e8f6598484439898bc0b6fab89";
        private const string A56Hash = "c35d3ae0e0bb283645ad4f1c54cd42a531b05625eb443a32eb7c67b3fd48045c";

        private sealed class ImportHook
        {
            internal readonly string Name;
            internal readonly int Target;
            internal readonly int[] Calls;
            internal readonly int[] TailJumps;
            internal readonly bool Indirect;
            internal readonly InlineRewrite[] Rewrites;

            internal ImportHook(string name, int target, params int[] calls)
                : this(name, target, false, calls) { }

            internal ImportHook(string name, int target, bool indirect, params int[] calls)
                : this(name, target, indirect, calls, new int[0]) { }

            internal ImportHook(string name, int target, int[] calls, int[] tailJumps)
                : this(name, target, false, calls, tailJumps) { }

            private ImportHook(string name, int target, bool indirect, int[] calls, int[] tailJumps)
            {
                Name = name;
                Target = target;
                Calls = calls;
                TailJumps = tailJumps;
                Indirect = indirect;
                Rewrites = new InlineRewrite[0];
            }

            internal ImportHook(string name, InlineRewrite[] rewrites) : this(name, 0, new int[0])
            {
                Rewrites = rewrites;
            }

            internal static ImportHook TailJump(string name, int target, int site)
            {
                return new ImportHook(name, target, new int[0], new[] { site });
            }
        }

        private readonly string root;
        private readonly string launchFile;
        private readonly string runtimeFolder;
        private readonly string profileFile;

        internal ForkRuntime(ForkInstall fork)
        {
            root = fork.Folder;
            launchFile = Path.Combine(root, ExeName);
            runtimeFolder = Path.Combine(root, "workshop-bridge", "runtime");
            profileFile = Path.Combine(runtimeFolder, "profile.tsv");
        }

        internal void Install()
        {
            using (var linked = Assembly.GetExecutingAssembly().GetManifestResourceStream("Pzre.SourceLinkedWorkshop"))
                Install(linked);
        }

        private void Install(Stream linked)
        {
            string[] identity = linked == null ? null :
                Encoding.ASCII.GetString(Resource("Pzre.SourceLinkedIdentity")).Split('\t');
            if (linked != null && identity.Length != 3)
                throw new InvalidDataException("The source-linked Workshop package has an invalid build identity.");

            string runtimePath = Path.Combine(root, DllName);
            bool linkedInstalled = linked != null && File.Exists(launchFile) &&
                new FileInfo(launchFile).Length == linked.Length && ForkInstall.HashFile(launchFile) == identity[1];
            // Steam or a copied update can replace pz.exe while retaining its size
            // and modification date. Check the image before trusting a cached launch.
            byte[] original = ReadOriginal();
            string layout = DetectLayout(original);
            string stamp = QuickStamp() + "\t" + layout;
            string stampPath = launchFile + ".stamp";
            if (File.Exists(launchFile) && File.Exists(stampPath) &&
                File.Exists(runtimePath) &&
                File.Exists(Path.Combine(runtimeFolder, "bridge.jar")) &&
                File.Exists(Path.Combine(runtimeFolder, "fjl.jar")) &&
                File.Exists(Path.Combine(runtimeFolder, "layout.txt")) &&
                File.Exists(Path.Combine(runtimeFolder, "stock-lua-api.tsv")) &&
                string.Equals(File.ReadAllText(stampPath), stamp, StringComparison.Ordinal) &&
                (linked == null || (linkedInstalled && ForkInstall.HashFile(runtimePath) == identity[2])))
                return;

            if (linked != null && layout != "ef4deb575")
                throw new InvalidDataException("The source-linked Workshop package requires the pinned ef4deb575 engine.");
            byte[] patched = BuildLaunchImage(original, layout);
            byte[] native = Resource("Pzre.WorkshopRuntime");
            if (linked != null)
            {
                if (ForkInstall.Hash(patched) != identity[0] || ForkInstall.Hash(native) != identity[2])
                    throw new InvalidDataException("The source-linked executable requires its matching Workshop hooks and runtime DLL.");
                if (!linkedInstalled && ForkInstall.Hash(linked) != identity[1])
                    throw new InvalidDataException("The embedded source-linked Workshop executable differs from its build receipt.");
                linked.Position = 0;
            }
            byte[] java = Resource("Pzre.JavaBridge");
            byte[] fjl = Resource("Pzre.FjlRuntime");
            byte[] brand = Resource("Pzre.Brand");
            byte[] notice = Resource("Pzre.LuaNotice");
            byte[] stockApi = Resource("Pzre.StockLuaApi");
            Directory.CreateDirectory(runtimeFolder);
            WriteIfChanged(runtimePath, native);
            WriteIfChanged(Path.Combine(runtimeFolder, "bridge.jar"), java);
            WriteIfChanged(Path.Combine(runtimeFolder, "fjl.jar"), fjl);
            StageGameLibraries(runtimeFolder, Path.GetDirectoryName(runtimePath));
            string brandFolder = Path.Combine(runtimeFolder, "media", "ui");
            Directory.CreateDirectory(brandFolder);
            WriteIfChanged(Path.Combine(brandFolder, "pzre-re.png"), brand);
            WriteIfChanged(Path.Combine(runtimeFolder, "Lua-LICENSE.txt"), notice);
            // The Build 42 Lua API, typed, for the runtime's fallback for stock methods it does not implement.
            WriteIfChanged(Path.Combine(runtimeFolder, "stock-lua-api.tsv"), stockApi);
            WriteIfChanged(Path.Combine(runtimeFolder, "layout.txt"),
                Encoding.ASCII.GetBytes(layout + "\r\n"));
            if (linked == null)
                WriteIfChanged(launchFile, patched);
            else if (!linkedInstalled)
                ForkInstall.WriteAtomic(launchFile, linked.CopyTo);
            WriteIfChanged(stampPath, Encoding.ASCII.GetBytes(stamp));
        }

        internal string Configure(Catalog catalog, string[] ids, IEnumerable<string> scripts, IEnumerable<string> archives,
            string javaHome, bool replaceNativeUi = false, string language = "EN", bool classicVanillaUi = false)
        {
            byte[] contents;
            return Configure(catalog, ids, scripts, archives, javaHome, out contents, replaceNativeUi, language, null, classicVanillaUi);
        }

        internal string Configure(Catalog catalog, string[] ids, IEnumerable<string> scripts, IEnumerable<string> archives,
            string javaHome, out byte[] contents, bool replaceNativeUi = false, string language = "EN", Func<WorkshopMod, bool> compatible = null, bool classicVanillaUi = false)
        {
            EnsureInstalled();
            Install();
            var lua = new List<LuaAsset>();
            var jars = new List<string>();
            var legacy = new List<string>();
            var javaSkips = new List<string>();
            var preview = new List<LuaAsset>();
            var resolved = catalog.Resolve(ids, compatible ?? WorkshopMod.CanTryRuntime, true).ToArray();
            foreach (var mod in resolved)
            {
                foreach (var asset in mod.LuaSources)
                    lua.Add(asset);
                jars.AddRange(mod.BridgeJavaArchives);
                foreach (string jar in mod.FjlJavaArchives)
                    legacy.Add("fjl\t" + ProfileValue(mod.Id) + "\t" + ProfileValue(jar));
                if (mod.ZombieBuddyCandidate)
                    legacy.Add("zb\t" + ProfileValue(mod.Id) + "\t" + ProfileValue(mod.Folder) + "\t" +
                        ProfileValue(mod.ZombieBuddyArchive) + "\t" + ProfileValue(mod.ZombieBuddyPackage));
                if (mod.ZombieBuddySkipReason != null)
                    javaSkips.Add("java-skip\t" + ProfileValue(mod.Id) + "\t" + ProfileValue(mod.ZombieBuddySkipReason));
                else if (mod.Status == "Lua with Java unavailable")
                    javaSkips.Add("java-skip\t" + ProfileValue(mod.Id) + "\t" + ProfileValue(mod.Detail));
                if (mod.Id.Equals("KJCharacterStudio", StringComparison.Ordinal))
                    preview.AddRange(mod.LuaSources.Where(asset =>
                        asset.Module == "KJCS/KJCS_Core" || asset.Module == "KJCS/KJCS_Avatar" ||
                        asset.Module == "KJCS/KJCS_Presets"));
            }
            foreach (string script in scripts.Select(Path.GetFullPath))
            {
                if (!File.Exists(script) || !script.EndsWith(".lua", StringComparison.OrdinalIgnoreCase))
                    throw new ArgumentException("Lua file is unavailable: " + script);
                lua.Add(new LuaAsset { Module = Path.GetFileNameWithoutExtension(script), Path = script, Phase = int.MaxValue });
            }
            foreach (string jar in archives.Select(Path.GetFullPath))
            {
                if (!File.Exists(jar) || !Catalog.IsBridgeJar(jar))
                    throw new ArgumentException("The JAR needs a Pzre-Entrypoint manifest attribute: " + jar);
                jars.Add(jar);
            }
            var rows = new List<string> { ProfileHeader };
            foreach (string id in ids.Distinct(StringComparer.Ordinal))
                rows.Add("mod\t" + ProfileValue(id));
            foreach (var mod in resolved)
                rows.Add("active\t" + ProfileValue(mod.Id));
            foreach (var mod in resolved)
            {
                rows.Add("mod-root\t" + ProfileValue(mod.Id) + "\t" + ProfileValue(mod.Folder));
                // A versioned package can ship catalogs outside media, even with no media folder.
                if (mod.ContentVersion != "common")
                    rows.Add("mod-version\t" + ProfileValue(mod.Id) + "\t" + ProfileValue(mod.ContentVersion));
                foreach (var line in File.ReadLines(mod.Manifest).Select(value => value.Trim()))
                {
                    const string tag = "renamedFromId=";
                    if (line.StartsWith(tag, StringComparison.Ordinal) && line.Substring(tag.Length).Trim().Length > 0)
                        rows.Add("mod-storage-alias\t" + ProfileValue(mod.Id) + "\t" +
                            ProfileValue(line.Substring(tag.Length).Trim()));
                }
                foreach (string layer in new[] { "common", mod.ContentVersion }.Distinct(StringComparer.OrdinalIgnoreCase))
                {
                    string media = Path.Combine(mod.Folder, layer, "media");
                    if (Directory.Exists(media))
                        rows.Add("media-root\t" + ProfileValue(media));
                }
            }
            string layout = File.ReadAllText(Path.Combine(runtimeFolder, "layout.txt")).Trim();
            bool decemberBuild = layout == "8e26fe268" || layout == "d4f04ee7b" || layout == "a56fb6516" || layout == "1b6561cfb" || layout == "c7d4c2dc2";
            bool mappedUi = layout == "deb8f98f7" || layout == "5ac21e1a8" || layout == "f95f254a1" || decemberBuild;
            if (decemberBuild) rows.AddRange(WardrobeBake.ScriptOutfits(resolved));
            if ((replaceNativeUi || classicVanillaUi) && !mappedUi)
                throw new InvalidOperationException("Replacing the native interface requires a mapped UI build (deb8f98f7, 5ac21e1a8, f95f254a1, 8e26fe268, d4f04ee7b, a56fb6516, 1b6561cfb, or c7d4c2dc2).");
            if (mappedUi)
                rows.Add(classicVanillaUi ? "ui\tclassic" : (replaceNativeUi ? "ui\tmod" : "ui\tfork"));
            if (!StockTranslations.Codes.Contains(language))
                throw new ArgumentException("Use EN, RU, PL, CN, DE or ES for language.");
            if (language != "EN") rows.Add("language\t" + language);
            Dictionary<string, string> labels = null;
            bool stockAnimals = layout == "de755460d";
            if (lua.Count > 0 || stockAnimals || language != "EN" || classicVanillaUi)
            {
                string stockLua = catalog.StockFolders().Select(folder => Path.Combine(folder, "media", "lua"))
                    .FirstOrDefault(path => File.Exists(Path.Combine(path, "shared", "ISBaseObject.lua")));
                if (stockLua != null)
                    rows.Add("stock-lua\t" + ProfileValue(stockLua));
                string userLua = ForkInstall.UserLuaFolder();
                if (userLua.Length > 0)
                    rows.Add("user-lua\t" + ProfileValue(userLua));
                string translations = StockTranslations.Prepare(runtimeFolder, catalog, resolved, language, out labels);
                if (translations != null)
                    rows.Add("translations\t" + ProfileValue(translations));
            }
            if (lua.Count > 0 || legacy.Count > 0 || stockAnimals || classicVanillaUi)
                rows.Add("stock\t" + ProfileValue(catalog.StockVersion));
            if (jars.Count > 0 || legacy.Count > 0)
            {
                string jdk = FindJavaHome(catalog, javaHome, legacy.Count > 0 ? 25 : 17);
                rows.Add("jdk\t" + ProfileValue(jdk));
            }
            foreach (var script in lua.GroupBy(asset => new { asset.Phase, asset.Module })
                .Select(group => group.Last()).OrderBy(asset => asset.Phase))
                rows.Add("lua\t" + ProfileValue(script.Module) + "\t" + ProfileValue(script.Path));
            foreach (string jar in jars.Distinct(StringComparer.OrdinalIgnoreCase))
                rows.Add("java\t" + ProfileValue(jar));
            foreach (var script in preview)
                rows.Add("character-preview\t" + ProfileValue(script.Module) + "\t" + ProfileValue(script.Path));
            if (legacy.Count > 0)
            {
                foreach (var stockFolder in catalog.StockFolders())
                {
                    string stockJar = Path.Combine(stockFolder, "projectzomboid.jar");
                    if (File.Exists(stockJar))
                        rows.Add("stock-jar\t" + ProfileValue(stockJar));
                }
            }
            string zombieBuddyApi = null;
            if (resolved.Any(mod => mod.ZombieBuddyCandidate))
            {
                var provider = catalog.Mods.FirstOrDefault(mod =>
                    mod.Id.Equals("ZombieBuddy", StringComparison.OrdinalIgnoreCase) && Directory.Exists(mod.Folder));
                if (provider != null)
                    zombieBuddyApi = Directory.GetFiles(provider.Folder, "*.jar", SearchOption.AllDirectories)
                        .Where(path => Path.GetFileName(path).IndexOf("ZombieBuddy", StringComparison.OrdinalIgnoreCase) >= 0)
                        .OrderBy(path => path.Length).FirstOrDefault();
            }
            if (zombieBuddyApi != null)
            {
                // The provider API classes share a package with FJL's unsigned
                // subset, so the signed Workshop JAR cannot join the classpath
                // as-is. Stage an unsigned copy (signatures stripped) instead.
                string unsignedApi = Path.Combine(runtimeFolder, "zb-api.jar");
                string unsignedStamp = unsignedApi + ".sha256";
                string sourceHash = ForkInstall.HashFile(zombieBuddyApi);
                if (!File.Exists(unsignedApi) || !File.Exists(unsignedStamp) ||
                    File.ReadAllText(unsignedStamp) != sourceHash)
                {
                    using (var source = System.IO.Compression.ZipFile.OpenRead(zombieBuddyApi))
                    using (var target = System.IO.Compression.ZipFile.Open(unsignedApi + ".tmp",
                        System.IO.Compression.ZipArchiveMode.Create))
                    {
                        foreach (var entry in source.Entries)
                        {
                            string name = entry.FullName;
                            if (name.EndsWith(".SF", StringComparison.OrdinalIgnoreCase) ||
                                name.EndsWith(".RSA", StringComparison.OrdinalIgnoreCase) ||
                                name.EndsWith(".DSA", StringComparison.OrdinalIgnoreCase) ||
                                name.Equals("META-INF/MANIFEST.MF", StringComparison.OrdinalIgnoreCase))
                                continue;
                            var copy = target.CreateEntry(name);
                            using (var input = entry.Open())
                            using (var output = copy.Open())
                                input.CopyTo(output);
                        }
                    }
                    if (File.Exists(unsignedApi)) File.Delete(unsignedApi);
                    File.Move(unsignedApi + ".tmp", unsignedApi);
                    File.WriteAllText(unsignedStamp, sourceHash);
                }
                rows.Add("zb-api\t" + ProfileValue(unsignedApi));
            }
            if (legacy.Count > 0 || jars.Count > 0)
            {
                string math = StockJavaMath.Prepare(runtimeFolder, catalog);
                if (math != null)
                    rows.Add("java-math\t" + math);
            }
            rows.AddRange(legacy);
            rows.AddRange(javaSkips);
            string crafting;
            string items;
            string sound = null;
            string vehicles = null;
            string tiles = null;
            string wardrobe = null;
            string animation = null;
            string fluids = null;
            string maps = null;
            Dictionary<string, string> aliases;
            BakeProgress.Report("Checking item bakes...", 0.03);
            rows.AddRange(ItemBake.Prepare(root, runtimeFolder, catalog, resolved, out items, out aliases));
            if (layout == "c7d4c2dc2" || layout == "1b6561cfb" || layout == "a56fb6516" || layout == "d4f04ee7b" || layout == "8e26fe268" || layout == "5ac21e1a8")
                rows.AddRange(ItemBake.ModelRows(resolved));
            BakeProgress.Report("Checking crafting recipes...", 0.06);
            rows.AddRange(CraftingBake.Prepare(root, runtimeFolder, catalog, resolved, aliases, out crafting));
            if (layout == "ef4deb575")
            {
                rows.AddRange(SoundBake.Prepare(root, runtimeFolder, resolved, out sound));
                rows.AddRange(VehicleBake.Prepare(root, runtimeFolder, catalog, resolved, out vehicles));
            }
            // These builds load the TWNC 6 / TWPG 1 / TWND 2 trio through the asset redirects.
            bool mapBakedTown = false;
            if (layout == "c7d4c2dc2" || layout == "1b6561cfb" || layout == "a56fb6516" || layout == "d4f04ee7b")
            {
                BakeProgress.Report("Checking map bakes...", 0.08);
                var mapRows = MapBake.Prepare(root, runtimeFolder, catalog, resolved, out maps).ToList();
                mapBakedTown = mapRows.Any(r => r.StartsWith("asset\tdata/town/catalog.twnc.cbor\t", StringComparison.OrdinalIgnoreCase));
                rows.AddRange(mapRows);
            }
            // Only run standalone TownTileBake when MapBake did not already bake a unified town catalog/atlas/depth set.
            if (!mapBakedTown && (layout == "ef4deb575" || layout == "deb8f98f7" ||
                layout == "d4f04ee7b" || layout == "a56fb6516" || layout == "1b6561cfb" || layout == "c7d4c2dc2"))
            {
                BakeProgress.Report("Checking tile packs...", 0.88);
                rows.AddRange(TownTileBake.Prepare(root, runtimeFolder, resolved, out tiles));
            }
            // Both December builds have a pzrbak with the same zombie and grooming domains and data/zombie outputs.
            if (layout == "ef4deb575" || layout == "deb8f98f7" || decemberBuild)
            {
                BakeProgress.Report("Checking wardrobe & outfits...", 0.94);
                rows.AddRange(WardrobeBake.Prepare(root, runtimeFolder, catalog, resolved, rows, aliases, out wardrobe));
            }
            if (layout == "ef4deb575")
            {
                rows.AddRange(AnimationBake.Prepare(root, runtimeFolder, catalog, resolved, rows, out animation));
            }
            if (layout == "5ac21e1a8")
                rows.AddRange(WorldFluidBake.Prepare(root, runtimeFolder, resolved, out fluids, rows));
            BakeProgress.Report("Finalizing runtime profile...", 0.99);
            if (language != "EN") StockTranslations.LocalizeAssets(root, rows, labels);
            rows.AddRange(SandboxOptionsStore.ProfileRows(root));
            contents = new UTF8Encoding(false).GetBytes(string.Join("\r\n", rows) + "\r\n");
            ForkInstall.WriteAtomic(profileFile, contents);
            // Stage game-libs.jar and FMOD/ImGui natives after profile.tsv exists so fresh installs work on first launch.
            StageGameLibraries(runtimeFolder, root);
            BakeProgress.Clear();
            var summaries = new[] { crafting, items, sound, vehicles, tiles, wardrobe, animation, fluids, maps }
                .Where(message => !string.IsNullOrEmpty(message)).ToArray();
            return summaries.Length == 0 ? null : string.Join(" ", summaries);
        }

        internal string SelectedLanguage()
        {
            if (!File.Exists(profileFile)) return "EN";
            string row = File.ReadLines(profileFile).FirstOrDefault(s => s.StartsWith("language\t", StringComparison.Ordinal));
            return row != null && StockTranslations.Codes.Contains(row.Substring(9)) ? row.Substring(9) : "EN";
        }

        internal string[] SelectedMods()
        {
            if (!File.Exists(profileFile))
                return new string[0];
            return File.ReadLines(profileFile).Where(line => line.StartsWith("mod\t", StringComparison.Ordinal))
                .Select(line => line.Substring("mod\t".Length)).ToArray();
        }

        internal bool SelectedModUi()
        {
            if (!File.Exists(profileFile))
                return false;
            string[] settings = File.ReadAllLines(profileFile);
            string ui = settings.LastOrDefault(line => line == "ui\tmod" || line == "ui\tclassic" || line == "ui\tfork");
            if (ui != null)
                return ui == "ui\tmod" || ui == "ui\tclassic";

            // Older profiles recorded only the checked state. Prefer replacement for the
            // f95 interfaces that are intended to take over the game HUD.
            string layout = Path.Combine(runtimeFolder, "layout.txt");
            return File.Exists(layout) && File.ReadAllText(layout).Trim() == "f95f254a1" &&
                settings.Any(line => string.Equals(line, "mod\tCommonSenseRebornTest", StringComparison.OrdinalIgnoreCase) ||
                    string.Equals(line, "mod\tFadedsClearViewUI", StringComparison.OrdinalIgnoreCase));
        }

        internal bool SelectedClassicUi()
        {
            if (!File.Exists(profileFile))
                return false;
            string[] settings = File.ReadAllLines(profileFile);
            string ui = settings.LastOrDefault(line => line == "ui\tmod" || line == "ui\tclassic" || line == "ui\tfork");
            return ui == "ui\tclassic";
        }

        internal void ClearProfile()
        {
            EnsureInstalled();
            ForkInstall.WriteAtomic(profileFile, Encoding.ASCII.GetBytes(ProfileHeader + "\r\n"));
        }

        internal Process Launch(byte[] profile = null, bool captureErrors = false, bool profileMods = false, bool safeVulkan = false, bool devDebug = false, bool olderGpu = false)
        {
            EnsureInstalled();
            Install();
            if (profile == null)
                profile = File.Exists(profileFile) ? File.ReadAllBytes(profileFile) : Encoding.ASCII.GetBytes(ProfileHeader + "\r\n");

            if (safeVulkan)
            {
                var safeSpvRows = SafeVulkanShaders.Prepare(root, runtimeFolder);
                if (safeSpvRows.Count > 0)
                {
                    var text = new StringBuilder(Encoding.UTF8.GetString(profile));
                    if (text.Length > 0 && text[text.Length - 1] != '\n')
                        text.Append("\r\n");
                    foreach (string spvRow in safeSpvRows)
                        text.Append(spvRow).Append("\r\n");
                    profile = Encoding.UTF8.GetBytes(text.ToString());
                }
            }

            string fileName = "launch-" + Guid.NewGuid().ToString("N") + ".tsv";
            string snapshot = Path.Combine(runtimeFolder, fileName);
            ForkInstall.WriteAtomic(snapshot, profile);
            try
            {
                var info = new ProcessStartInfo(launchFile) {
                    WorkingDirectory = root, UseShellExecute = false, RedirectStandardError = captureErrors
                };
                info.EnvironmentVariables[LaunchProfileVariable] = fileName;
                info.EnvironmentVariables["PZRE_WORKSHOP_MOD_PROFILER"] = profileMods ? "1" : "0";
                info.EnvironmentVariables["PZRE_WORKSHOP_DEBUG"] = devDebug ? "1" : "0";
                // "force" in the launcher's own environment also hides the features on a card that has them.
                info.EnvironmentVariables["PZRE_WORKSHOP_OLDER_GPU"] = !olderGpu ? "0" :
                    Environment.GetEnvironmentVariable("PZRE_WORKSHOP_OLDER_GPU") == "force" ? "force" : "1";
                try { File.Delete(Path.Combine(runtimeFolder, "older-gpu.txt")); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                if (safeVulkan)
                {
                    info.EnvironmentVariables["VK_LOADER_LAYERS_DISABLE"] = "~implicit~";
                    info.EnvironmentVariables["DISABLE_VK_LAYER_VALVE_steam_overlay_1"] = "1";
                    info.EnvironmentVariables["DISABLE_VK_LAYER_EOS_OVERLAY_1"] = "1";
                    info.EnvironmentVariables["OBS_VKCAPTURE"] = "0";
                }
                string row = Encoding.UTF8.GetString(profile).Split('\n')
                    .FirstOrDefault(line => line.StartsWith("language\t", StringComparison.Ordinal));
                string code = row == null ? "EN" : row.Substring(9).Trim();
                string companion = Path.Combine(Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location), "offline");
                string python = Path.Combine(companion, "pythonw.exe");
                string channel = @"Local\PzreTranslate-" + Guid.NewGuid().ToString("N");
                bool translate = code != "EN" && StockTranslations.Codes.Contains(code) &&
                    File.Exists(python) && File.Exists(Path.Combine(companion, "worker.py")) &&
                    File.Exists(Path.Combine(companion, "models", code, "model", "model.bin"));
                info.EnvironmentVariables.Remove("PZRE_TRANSLATION_CHANNEL");
                if (translate) info.EnvironmentVariables["PZRE_TRANSLATION_CHANNEL"] = channel;
                var process = Process.Start(info);
                if (process == null)
                    throw new InvalidOperationException("PZ: RE could not be started.");
                if (translate)
                {
                    try
                    {
                        var worker = new ProcessStartInfo(python, "-I -B worker.py " + code + " " + process.Id + " " + channel) {
                            UseShellExecute = false, WorkingDirectory = companion, CreateNoWindow = true
                        };
                        using (Process.Start(worker)) { }
                    }
                    catch (System.ComponentModel.Win32Exception) { /* Dictionary translation remains available. */ }
                }
                return process;
            }
            catch
            {
                try { File.Delete(snapshot); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                throw;
            }
        }

        private string QuickStamp()
        {
            var exe = new FileInfo(Path.Combine(root, "pz.exe"));
            var assembly = Assembly.GetExecutingAssembly();
            var bridge = new FileInfo(assembly.Location);
            return exe.Length + "\t" + exe.LastWriteTimeUtc.Ticks + "\t" +
                assembly.GetName().Version + "\t" + bridge.Length + "\t" + bridge.LastWriteTimeUtc.Ticks;
        }

        private byte[] ReadOriginal()
        {
            byte[] original = File.ReadAllBytes(Path.Combine(root, "pz.exe"));
            if (original.Length < 0x40 || original[0] != (byte)'M' || original[1] != (byte)'Z')
                throw new InvalidDataException("pz.exe is not a Windows executable.");
            int pe = I32(original, 0x3c);
            if (pe < 0 || pe > original.Length - 26 || original[pe] != (byte)'P' || original[pe + 1] != (byte)'E' ||
                BitConverter.ToUInt16(original, pe + 24) != 0x20B)
                throw new InvalidDataException("pz.exe is not a 64-bit Windows executable.");
            return original;
        }

        private static string DetectLayout(byte[] original)
        {
            string hash = ForkInstall.Hash(original);
            if (hash == ForkInstall.SupportedHash)
                return "3813ee58b";
            if (hash == De755Hash)
                return "de755460d";
            if (hash == Ef4Hash)
                return "ef4deb575";
            if (hash == Deb8Hash)
                return "deb8f98f7";
            if (hash == FiveAcHash)
                return "5ac21e1a8";
            if (hash == F95Hash)
                return "f95f254a1";
            if (hash == EightEHash)
                return "8e26fe268";
            if (hash == D4Hash)
                return "d4f04ee7b";
            if (hash == B1Hash)
                return "1b6561cfb";
            if (hash == C7Hash)
                return "c7d4c2dc2";
            if (hash == A56Hash)
                return "a56fb6516";
            throw new InvalidDataException("Unsupported PZ:RE build (pz.exe SHA-256 " + hash + "). Update the Workshop Bridge before launching this build.");
        }

        internal static string[] Ef4AnimatorVariableNames(string executable)
        {
            const int table = 0x8dfb98;
            const int nativeVariables = 164;
            byte[] image = File.ReadAllBytes(executable);
            if (DetectLayout(image) != "ef4deb575")
                throw new InvalidDataException("The animation variable table requires ef4deb575.");
            int pe = I32(image, 0x3c);
            int count = BitConverter.ToUInt16(image, pe + 6);
            int optional = pe + 24;
            int sections = optional + BitConverter.ToUInt16(image, pe + 20);
            ulong imageBase = BitConverter.ToUInt64(image, optional + 24);
            var names = new string[nativeVariables];
            for (int index = 0; index < names.Length; index++)
            {
                // anim_load reads this table as Odin strings before adding the graph's own variables.
                int entry = Offset(image, sections, count, table + index * 16);
                ulong address = BitConverter.ToUInt64(image, entry);
                long length = BitConverter.ToInt64(image, entry + 8);
                if (address < imageBase || address - imageBase > int.MaxValue || length <= 0 || length > 256)
                    throw new InvalidDataException("The fork has an invalid animation variable table.");
                int position = Offset(image, sections, count, (int)(address - imageBase));
                names[index] = Encoding.UTF8.GetString(image, position, (int)length);
            }
            return names;
        }

        private static List<ImportHook> FindImportHooks(byte[] original)
        {
            int createSlot = ImportSlot(original, "KERNEL32.dll", "CreateFileW");
            int createAnsi = ImportSlot(original, "KERNEL32.dll", "CreateFileA");
            int attrSlot = ImportSlot(original, "KERNEL32.dll", "GetFileAttributesW");
            int attrExSlot = ImportSlot(original, "KERNEL32.dll", "GetFileAttributesExW");
            int pumpSlot = ImportSlot(original, "SDL2.dll", "SDL_PumpEvents");
            int[] creates = IndirectCalls(original, createSlot);
            int[] createsAnsi = IndirectCalls(original, createAnsi);
            int[] attrs = attrSlot >= 0 ? IndirectCalls(original, attrSlot) : new int[0];
            int[] attrsEx = attrExSlot >= 0 ? IndirectCalls(original, attrExSlot) : new int[0];
            int[] pumps = IndirectCalls(original, pumpSlot);
            if (creates.Length == 0 || pumps.Length == 0)
                throw new InvalidDataException("pz.exe does not call CreateFileW and SDL_PumpEvents through its import table.");
            var hooks = new List<ImportHook> {
                new ImportHook("PzreCreateFileW", createSlot, true, creates),
                new ImportHook("PzrePumpEvents", pumpSlot, true, pumps)
            };
            if (createsAnsi.Length > 0)
                hooks.Add(new ImportHook("PzreCreateFileA", createAnsi, true, createsAnsi));
            if (attrs.Length > 0)
                hooks.Add(new ImportHook("PzreGetFileAttributesW", attrSlot, true, attrs));
            if (attrsEx.Length > 0)
                hooks.Add(new ImportHook("PzreGetFileAttributesExW", attrExSlot, true, attrsEx));
            // Passes straight through unless the launch asks for the older GPU option.
            int vulkanSlot;
            try { vulkanSlot = ImportSlot(original, "SDL2.dll", "SDL_Vulkan_GetVkGetInstanceProcAddr"); }
            catch (InvalidDataException) { vulkanSlot = -1; }
            int[] vulkan = vulkanSlot >= 0 ? IndirectCalls(original, vulkanSlot) : new int[0];
            if (vulkan.Length > 0)
                hooks.Add(new ImportHook("PzreVulkanLoader", vulkanSlot, true, vulkan));
            return hooks;
        }

        private static int ImportSlot(byte[] image, string library, string function)
        {
            int coff = I32(image, 0x3c) + 4;
            int optional = coff + 20;
            int count = BitConverter.ToUInt16(image, coff + 2);
            int sections = optional + BitConverter.ToUInt16(image, coff + 16);
            int desc = Offset(image, sections, count, I32(image, optional + 120));
            while (I32(image, desc) != 0 || I32(image, desc + 12) != 0 || I32(image, desc + 16) != 0)
            {
                string name = ReadZ(image, Offset(image, sections, count, I32(image, desc + 12)));
                if (name.Equals(library, StringComparison.OrdinalIgnoreCase))
                {
                    int iat = I32(image, desc + 16);
                    int thunk = I32(image, desc);
                    if (thunk == 0)
                        thunk = iat;
                    for (int index = 0; ; index++)
                    {
                        ulong value = BitConverter.ToUInt64(image, Offset(image, sections, count, thunk + index * 8));
                        if (value == 0)
                            break;
                        if ((value & 0x8000000000000000UL) != 0)
                            continue;
                        string imported = ReadZ(image, Offset(image, sections, count, (int)(value & 0x7FFFFFFF) + 2));
                        if (imported == function)
                            return iat + index * 8;
                    }
                }
                desc += 20;
            }
            throw new InvalidDataException("pz.exe does not import " + library + "!" + function + ".");
        }

        private static int[] IndirectCalls(byte[] image, int slot)
        {
            int coff = I32(image, 0x3c) + 4;
            int optional = coff + 20;
            int count = BitConverter.ToUInt16(image, coff + 2);
            int sections = optional + BitConverter.ToUInt16(image, coff + 16);
            var sites = new List<int>();
            for (int i = 0; i < count; i++)
            {
                int header = sections + i * 40;
                if ((I32(image, header + 36) & 0x20000000) == 0)
                    continue;
                int va = I32(image, header + 12);
                int rawSize = I32(image, header + 16);
                int raw = I32(image, header + 20);
                if (raw < 0 || rawSize < 6 || raw > image.Length || rawSize > image.Length - raw)
                    continue;
                for (int at = 0; at <= rawSize - 6; at++)
                {
                    if (image[raw + at] != 0xFF || (image[raw + at + 1] != 0x15 && image[raw + at + 1] != 0x25))
                        continue;
                    if ((long)va + at + 6 + I32(image, raw + at + 2) == slot)
                        sites.Add(va + at);
                }
            }
            return sites.ToArray();
        }

        private static string ReadZ(byte[] image, int offset)
        {
            int end = offset;
            while (end < image.Length && image[end] != 0)
                end++;
            return Encoding.ASCII.GetString(image, offset, end - offset);
        }

        private static void WriteIfChanged(string path, byte[] content)
        {
            var file = new FileInfo(path);
            if (!file.Exists || file.Length != content.Length || !File.ReadAllBytes(path).SequenceEqual(content))
                ForkInstall.WriteAtomic(path, content);
        }

        private void EnsureInstalled()
        {
            if (!File.Exists(launchFile) || !File.Exists(Path.Combine(root, DllName)) ||
                !File.Exists(Path.Combine(runtimeFolder, "bridge.jar")) || !File.Exists(Path.Combine(runtimeFolder, "fjl.jar")))
                throw new InvalidOperationException("Install the in-process Workshop runtime first.");
        }

        private static string FindJavaHome(Catalog catalog, string configured, int minimumVersion)
        {
            IEnumerable<string> candidates = new[] { Environment.GetEnvironmentVariable("JAVA_HOME") }
                .Concat(catalog.StockFolders().Select(folder => Path.Combine(folder, "jre64")));
            if (!string.IsNullOrWhiteSpace(configured))
                candidates = new[] { configured };
            string found = candidates.Where(path => !string.IsNullOrWhiteSpace(path)).Select(Path.GetFullPath)
                .FirstOrDefault(path => File.Exists(Path.Combine(path, "bin", "server", "jvm.dll")) &&
                    JavaVersion(path) >= minimumVersion);
            if (found == null)
                throw new FileNotFoundException("The selected Java mods need Windows x64 Java " + minimumVersion +
                    " or later. Use the Steam game runtime, JAVA_HOME, or --java-home.");
            return found;
        }

        private static int JavaVersion(string path)
        {
            string metadata = Path.Combine(path, "release");
            const string key = "JAVA_VERSION=";
            string line = File.Exists(metadata) ? File.ReadLines(metadata)
                .FirstOrDefault(value => value.StartsWith(key, StringComparison.Ordinal)) : null;
            int version;
            if (line != null && int.TryParse(line.Substring(key.Length).Trim('"').Split('.', '-', '+')[0], out version))
                return version;
            return FileVersionInfo.GetVersionInfo(Path.Combine(path, "bin", "server", "jvm.dll")).ProductMajorPart;
        }

        private static string ProfileValue(string value)
        {
            if (value.IndexOfAny(new[] { '\t', '\r', '\n' }) >= 0)
                throw new ArgumentException("Runtime profile entries cannot contain a tab or newline.");
            return value;
        }


        // Java mods expect the game's own LWJGL/JOML/trove libraries on the
        // classpath. Stage them from the user's installed stock JAR (named by
        // the runtime profile) instead of shipping stock game code.
        private static void StageGameLibraries(string runtimeFolder, string forkRoot)
        {
            try
            {
                string profile = Path.Combine(runtimeFolder, "profile.tsv");
                if (!File.Exists(profile)) return;
                string stockJar = null;
                foreach (string line in File.ReadAllLines(profile))
                {
                    string[] fields = line.Split('\t');
                    if (fields.Length >= 2 && fields[0] == "stock-jar") { stockJar = fields[1]; break; }
                }
                if (string.IsNullOrEmpty(stockJar) || !File.Exists(stockJar)) return;
                // Java audio mods load the game's FMOD natives from the game
                // folder; the fork does not ship them, so stage the user's own.
                string stockRoot = Path.GetDirectoryName(stockJar);
                if (forkRoot != null && stockRoot != null)
                {
                    foreach (string native in new[] { "fmod.dll", "fmodstudio.dll", "fmodintegration64.dll", "imgui-java64.dll" })
                    {
                        string from = Path.Combine(stockRoot, native);
                        string to = Path.Combine(forkRoot, native);
                        if (File.Exists(from) && !File.Exists(to)) File.Copy(from, to);
                    }
                }
                string target = Path.Combine(runtimeFolder, "game-libs.jar");
                string stamp = target + ".stamp";
                string sourceStamp = "v2:" + new FileInfo(stockJar).Length + ":" +
                    File.GetLastWriteTimeUtc(stockJar).Ticks;
                if (File.Exists(target) && File.Exists(stamp) &&
                    File.ReadAllText(stamp) == sourceStamp) return;
                using (var input = System.IO.Compression.ZipFile.OpenRead(stockJar))
                using (var memory = new MemoryStream())
                {
                    using (var output = new System.IO.Compression.ZipArchive(memory,
                        System.IO.Compression.ZipArchiveMode.Create, true))
                    {
                        foreach (var entry in input.Entries)
                        {
                            string name = entry.FullName;
                            if (!name.StartsWith("org/lwjgl/") && !name.StartsWith("org/joml/") &&
                                !name.StartsWith("gnu/trove/") && !name.StartsWith("windows/") &&
                                !name.StartsWith("fmod/") && !name.StartsWith("imgui/") &&
                                !name.StartsWith("com/fasterxml/jackson/") &&
                                !name.StartsWith("org/lwjglx/")) continue;
                            var copy = output.CreateEntry(name);
                            using (Stream from = entry.Open(), to = copy.Open()) from.CopyTo(to);
                        }
                    }
                    WriteIfChanged(target, memory.ToArray());
                }
                File.WriteAllText(stamp, sourceStamp);
            }
            catch (Exception)
            {
                // Library staging is best-effort; Java mods that need it report the gap.
            }
        }

        internal static byte[] Resource(string name)
        {
            using (var source = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (source == null)
                    throw new InvalidOperationException("This package is missing " + name + ".");
                using (var bytes = new MemoryStream())
                {
                    source.CopyTo(bytes);
                    return bytes.ToArray();
                }
            }
        }

        private static byte[] BuildLaunchImage(byte[] original, string layout, int version = 12)
        {
            if (layout != "3813ee58b")
            {
                if (version != 12)
                    throw new InvalidDataException("This pz.exe uses import hooks, which have no older launch image.");
                var imports = FindImportHooks(original);
                if (layout == "de755460d")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0xefa20, 0x35abc3));
                    imports.Add(new ImportHook("PzreDe755Play", 0x4510f0, 0x35e9ff));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x1da180, 0x35900f));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x6fc0c0, 0x19cf14));
                    imports.Add(new ImportHook("PzreDe755FloorModelsDraw", 0x1cb650, 0x4b7acf));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x5d26d0, 0x35901e, 0x19cf9c));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x5d26d0, 0x1048c7, 0x105664, 0x113721));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x5cad80, 0x5c6108, 0x5d2768, 0x5dfda7, 0x6ce606));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x5cad80, 0x5d6c34));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x5cb280, 0x5ce79f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x765664, 0x5cdc74));
                }
                if (layout == "deb8f98f7")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x5b5f70, 0x779bc3));
                    imports.Add(new ImportHook("PzreDeb8StepZombies", 0xe1360, 0x289899, 0x1fde83));
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0xdf9d0, 0xdee7f, 0xdf3d7));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x10a920, 0x10a6f1));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0xe4e20, 0x28b016));
                    imports.Add(new ImportHook("PzreDe755Play", 0x288380, 0x77e89f));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0xf4a50, 0xf5dcb));
                    imports.Add(new ImportHook("PzreDeb8DrawNativeUi", 0x2b9390, 0x2bded4, 0x2bfa1c));
                    imports.Add(new ImportHook("PzreDeb8RecordModelPreviews", 0x2b27d0, 0x2cc55b));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x5ff300, 0x3fac2e));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x1441d0, 0x3fac39));
                    imports.Add(new ImportHook("PzreDeb8FeedNativeUi", 0x7438c0,
                        0x8ba22, 0x8c0f8, 0x8c4a5, 0x8c5c6, 0x8c604, 0x8c694, 0x8e885, 0x6e203d));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x5bdce0, 0x777d1f));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x6b1b10, 0x1c4754));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x199b20, 0x777d2e, 0x1c47dc));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x199b20, 0x76f57, 0x77d84, 0x86981));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x191b80, 0x18d808, 0x199d38, 0x1a7c97, 0x3bc926));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x191b80, 0x19eee4));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x192f00, 0x19678f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7b2d72, 0x1954d4));
                }
                if (layout == "5ac21e1a8")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x20c150, 0x5fd1d3));
                    imports.Add(new ImportHook("PzreNativeDryingStart", 0x47ce70, 0x4852a9));
                    imports.Add(new ImportHook("PzreNativeDryingFinish", 0x4886b0, 0x48b655));
                    imports.Add(new ImportHook("PzreFiveAcHandcraftAppend", 0x32cdd0, 0x1d5956));
                    imports.Add(new ImportHook("PzreFiveAcHandcraftStart", 0x1d9050, 0x5beada));
                    imports.Add(new ImportHook("PzreFiveAcHandcraftFinish", 0x1da290, 0x5c026b));
                    imports.Add(new ImportHook("PzreFiveAcHandcraftMatch", 0x1d3060, 0x1d98c8, 0x1da3f7));
                    imports.Add(new ImportHook("PzreFiveAcHandcraftProducts", 0x1d7940, 0x1ddbea));
                    imports.Add(new ImportHook("PzreFiveAcEvolvedApply", 0x48fb10, 0x48d775));
                    imports.Add(new ImportHook("PzreMapObjectsInstallChunk", 0x66b010, 0x66a4ca));
                    imports.Add(new ImportHook("PzreFiveAcFloorModelsDraw", 0x5c2640, 0x666eb4));
                    imports.Add(new ImportHook("PzreNativeItemMove", 0x5b3480, 0x5c0cfd));
                    imports.Add(new ImportHook("PzreDe755Play", 0x71c690, 0x600f3f));
                    imports.Add(new ImportHook("PzreEvaluateLocalActorPose", 0x3d9930, 0x3d3410));
                    imports.Add(new ImportHook("PzreDeb8StepZombies", 0x338280, 0x71dc69, 0x5cd723));
                    imports.Add(new ImportHook("PzreFiveAcPopulationTick", 0x559700, 0x71dda4, 0x596a40));
                    imports.Add(new ImportHook("PzreFiveAcSeedPopulation", 0x5531e0, 0x684919));
                    imports.Add(new ImportHook("PzreFilterZombieSenses", 0x33da40, 0x339256, 0x33f54b));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x387d40, 0x5fb3bf));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x6cccd0, 0x594064));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0xd90e0, 0x5fb3ce, 0x5940ec));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0xd90e0, 0x29e297, 0x29f0c4, 0x2adcc1));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0x17d9f0, 0x182844, 0x18493c));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0x319a30,
                        0x2b2d72, 0x2b344d, 0x2b37fb, 0x2b391c, 0x2b395a, 0x2b39ea, 0x2b7e05, 0x6fe09d));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x176a30, 0x191a8b));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x51e8e0, 0xf707e));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x3d9930, 0xf7089));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0xd1100, 0xccd88, 0xd92f8, 0x1408e6));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0xd1100, 0xdef14));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0xd2500, 0xd5d4f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7b7e4c, 0xd4af4));
                }
                if (layout == "f95f254a1")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x44ba90, 0x50ecd3));
                    imports.Add(new ImportHook("PzreF95SyncPlayerAnimation", 0x7051a0, 0x70918b));
                    imports.Add(new ImportHook("PzreF95ApplyClipEvent", 0x4047d0,
                        0x405347, 0x4056f4, 0x4058d5, 0x405a45, 0x405b85, 0x405d09, 0x405db9, 0x406d7d));
                    imports.Add(new ImportHook("PzreF95CollectActionEquipment", 0x244cd0, 0x246128));
                    imports.Add(new ImportHook("PzreDe755Play", 0x58a320, 0x512a3f));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x716260, 0x50cebf));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x6457c0, 0x341b44));
                    imports.Add(new ImportHook("PzreDeb8StepZombies", 0x548a00, 0x58b7e9, 0x37b3e3));
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0x547070, 0x54651f, 0x546a77));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x570310, 0x5700e1));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0x54c530, 0x58cf56));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0x55a780, 0x55badb));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x72ad60, 0x73ece4));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x3ba220, 0x3d36db));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x419d20, 0x72b18e));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x46c410, 0x72b199));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0x3c0700, 0x3c52f4, 0x3c6e2c));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0xc33c0,
                        0x630a12, 0x6310e8, 0x631495, 0x6315b6, 0x6315f4, 0x631684, 0x6337e5, 0x6756a8));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x1cce50, 0x50cece, 0x341bcc));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x1cce50, 0x61c967, 0x61d704, 0x62bd31));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x1c5d60, 0x1c1028, 0x1ccee8, 0x1da427, 0x6ff816));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x1c5d60, 0x1d1934));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x1c6260, 0x1c956f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7898a8, 0x1c8324));
                }
                if (layout == "8e26fe268")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x19e90, 0xf96a3));
                    // ImGui's apply_cursor (imgui::end and its tail-called copy) asks app.set_cursor every frame.
                    imports.Add(new ImportHook("PzreEightESetCursor", 0x23e3b0, new[] { 0x2d5b57 }, new[] { 0x2bd7b3 }));
                    imports.Add(new ImportHook("PzreEightEStepZombies", 0x1c2b60, 0x193fb9, 0x675f13));
                    imports.Add(new ImportHook("PzreWorkshopPopulationFold", 0x4fcb70, 0x4fa1f0));
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0x1c0d00, 0x1c00cf, 0x1c0627));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x1ec600, 0x1ec3d1));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0x1c6680, 0x195ac4));
                    imports.Add(new ImportHook("PzreBuildActorFrames", 0x1bc0a0, 0xf70e4));
                    imports.Add(new ImportHook("PzrePrepareActorTracks", 0x1e1a80, 0x1bc321));
                    imports.Add(new ImportHook("PzreSampleActorFrames", 0x1c5f50, 0x1c50fb));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0x1d62c0, 0x1d763b));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x63da0, 0x7fcdb));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x1559e0, 0x35d7ae));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x3a6a00, 0x35d7b9));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x35d380, 0x371324));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0x6b2f0, 0x6fea4, 0x71dec));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0x2d2740,
                        0x4e6ff2, 0x4e76cd, 0x4e7a7b, 0x4e7b9c, 0x4e7bda, 0x4e7c6a, 0x4ec085, 0x76e10d));
                    imports.Add(new ImportHook("PzreDe755Play", 0x192b60, 0xfd41c));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x23d9d0, 0xf788f));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x73bed0, 0x63c85c));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x6abb00, 0xf789e, 0x63c8e4));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x6abb00, 0x4d2517, 0x4d3344, 0x4e1f41));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x6a3b10, 0x69f798, 0x6abd18, 0x6bad37, 0x70ba46));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x6a3b10, 0x6b1934));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x6a4f10, 0x6a876f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7c255a, 0x6a7514));
                }
                if (layout == "d4f04ee7b")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x6f4230, 0x33aff3));
                    // Both direct and tail calls must use the same cursor cache.
                    imports.Add(new ImportHook("PzreEightESetCursor", 0x755910, new[] { 0x40c987 }, new[] { 0x3f45e3 }));
                    imports.Add(new ImportHook("PzreEightEStepZombies", 0x292470, 0x72c119, 0x30f253));
                    imports.Add(new ImportHook("PzreWorkshopPopulationFold", 0x622630, 0x61fcb0));
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0x290610, 0x28f9df, 0x28ff37));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x2bbf10, 0x2bbce1));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0x295f90, 0x72dc24));
                    imports.Add(new ImportHook("PzreBuildActorFrames", 0x28b9b0, 0x338a04));
                    imports.Add(new ImportHook("PzrePrepareActorTracks", 0x2b1390, 0x28bc31));
                    imports.Add(new ImportHook("PzreSampleActorFrames", 0x295860, 0x294a0b));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0x2a5bd0, 0x2a6f4b));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x9f740, 0xaf92c));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x6c2270, 0x116aee));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x37b990, 0x116af9));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x1166c0, 0x12a664));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0xa31b0, 0xa4a94, 0xa50ac));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0x409570,
                        0x251652, 0x251d2d, 0x2520db, 0x2521fc, 0x25223a, 0x2522ca, 0x256915, 0x59fd5d));
                    imports.Add(new ImportHook("PzreDe755Play", 0x72acc0, 0x33ee3c));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x754f70, 0x3391d6));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x56d580, 0x2d5b9c));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x29ea0, 0x3391e5, 0x2d5c24));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x29ea0, 0x23c937, 0x23d764, 0x24c5a1));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x21eb0, 0x1db38, 0x2a0b8, 0x390d7, 0xee156));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x21eb0, 0x2fcd4));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x232b0, 0x26b0f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7c9d1c, 0x258b4));
                }
                if (layout == "1b6561cfb")
                {
                    // Text layout, measurement and drawing in the pinned 1b6561cfb build.
                    imports.Add(new ImportHook("PzreShapeLabel", 0x3f5050,
                        0x1ef6ca, 0x1f0d15, 0x1fb9ef, 0x1fbc83, 0x36f76e, 0x3f57b6, 0x3f5970, 0x76fb02));
                    imports.Add(new ImportHook("PzreReadLoot", 0x763880, 0x33ec3));
                    imports.Add(new ImportHook("PzreEightESetCursor", 0x6283f0, new[] { 0x78d7d7 }, new[] { 0x775373 }));
                    imports.Add(new ImportHook("PzreEightEStepZombies", 0x636240, 0x3496a9, 0x2c2f03));
                    // Population fold changed calling convention in 1b6561cfb. Leave the native call intact.
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0x6343e0, 0x633783, 0x633d0f));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x660350, 0x65fba4));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0x639d60, 0x34b1b4));
                    imports.Add(new ImportHook("PzreBuildActorFrames", 0x62f750, 0x31814));
                    imports.Add(new ImportHook("PzrePrepareActorTracks", 0x655160, 0x62f9d1));
                    imports.Add(new ImportHook("PzreSampleActorFrames", 0x639630, 0x6387db));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0x6499a0, 0x64ad1b));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x365670, 0x3822e8));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x302590, 0x3c427e));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0xe9fd0, 0x3c4289));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x3c3e50, 0x3d7ea4));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0x36d4d0, 0x371c24, 0x3736bc));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0x78a300,
                        0x4d9cb2, 0x4da39c, 0x4da5d8, 0x4da860, 0x4da8ad, 0x4da94c, 0x4df2f1, 0x7d51bf));
                    imports.Add(new ImportHook("PzreDe755Play", 0x348250, 0x38c6c));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x627a50, 0x32016));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x7a2630, 0x28904c));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x176860, 0x32025, 0x2890d4));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x176860, 0x4c5147, 0x4c5f74, 0x4d4db1));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x16e870, 0x16a5a8, 0x176a78, 0x185e27, 0x703ce6));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x16e870, 0x17c774));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x16fc70, 0x17366f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7d84e4, 0x172274));
                    imports.Add(new ImportHook("PzreFirearmTracer", 0x47a040, 0x473479));
                    // Both calls of worldmap_draw_quads in record_worldmap_pass: skip a batch the arena cannot hold.
                    imports.Add(new ImportHook("PzreWorldMapDrawQuads", 0x37a060, 0x378d15, 0x378d4a));
                    // The one call of cut_buildings: add the roomless bays and balconies above the player to what it hides.
                    imports.Add(new ImportHook("PzreCutBuildings", 0x558680, 0x55046a));
                }
                if (layout == "c7d4c2dc2")
                {
                    imports.Add(new ImportHook("PzreShapeLabel", 0x5d4640,
                        0x11e5bc, 0x11fcd1, 0x12adaf, 0x12b023, 0x74ff51, 0x5d4e46, 0x5d4ff0));
                    imports.Add(new ImportHook("PzreReadLoot", 0x176be0, 0x4dd9b3));
                    imports.Add(new ImportHook("PzreEightESetCursor", 0x7aca30, new[] { 0x26907 }, new[] { 0xcf23 }));
                    imports.Add(new ImportHook("PzreEightEStepZombies", 0x706860, 0x405e79, 0x1b9c83));
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0x704a00, 0x703da3, 0x70432f));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x730aa0, 0x7302f4));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0x70a410, 0x407984));
                    imports.Add(new ImportHook("PzreBuildActorFrames", 0x6fff40, 0x4d8bc4));
                    imports.Add(new ImportHook("PzrePrepareActorTracks", 0x7258b0, 0x7001c1));
                    imports.Add(new ImportHook("PzreSampleActorFrames", 0x709ce0, 0x708ea3));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0x71a0f0, 0x71b46b));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x66faf0, 0x680d27));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x6ce5d0, 0x628aae));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x5fa330, 0x628ab9));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x628680, 0x63cbb4));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0x674170, 0x675ae4, 0x6764d5));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0x232e0,
                        0x3d2d72, 0x3d345c, 0x3d3698, 0x3d3920, 0x3d396d, 0x3d3a0c, 0x3d6af1, 0x796845));
                    imports.Add(new ImportHook("PzreDe755Play", 0x404a20, 0x4e2f2f));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x7abce0, 0x4d9444));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x7623a0, 0x17cfac));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x38fe60, 0x4d9453, 0x17d034));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x38fe60, 0x3bc7a0, 0x3bd5c4, 0x3cdb31));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x388ac0, 0x383588, 0x390078, 0x39f417, 0x1f7d76));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x388ac0, 0x395d8c));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x389450, 0x38daef));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x82877c, 0x38bc34));
                    imports.Add(new ImportHook("PzreFirearmTracer", 0x481180, 0x47a949));
                    imports.Add(new ImportHook("PzreWorldMapDrawQuads", 0x756000, 0x755ac5, 0x755afa));
                    imports.Add(new ImportHook("PzreCutBuildings", 0x4cd00, 0x4428b));
                }
                if (layout == "a56fb6516")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x4683e0, 0x34a013));
                    imports.Add(new ImportHook("PzreEightESetCursor", 0x2c6c30, new[] { 0x2b48a7 }, new[] { 0x29c443 }));
                    imports.Add(new ImportHook("PzreEightEStepZombies", 0x300f70, 0x385ae9, 0x4a8023));
                    imports.Add(new ImportHook("PzreWorkshopPopulationFold", 0x68b250, 0x6888d0));
                    imports.Add(new ImportHook("PzreDeb8StoreZombieParts", 0x2ff110, 0x2fe4df, 0x2fea37));
                    imports.Add(new ImportHook("PzreDeb8DressZombieLayers", 0x32aa10, 0x32a7e1));
                    imports.Add(new ImportHook("PzreDeb8PrepareZombieDraw", 0x304a90, 0x3875f4));
                    imports.Add(new ImportHook("PzreBuildActorFrames", 0x2fa4b0, 0x347a24));
                    imports.Add(new ImportHook("PzrePrepareActorTracks", 0x31fe90, 0x2fa731));
                    imports.Add(new ImportHook("PzreSampleActorFrames", 0x304360, 0x30350b));
                    imports.Add(new ImportHook("PzreDeb8WakeFakeDeadZombie", 0x3146d0, 0x315a4b));
                    imports.Add(new ImportHook("PzreRecordModelPreviews", 0x3d5ee0, 0x3e60cc));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x11af80, 0x53ee));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x2727d0, 0x53f9));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x4fc0, 0x18f64));
                    imports.Add(new ImportHook("PzreDrawNativeUi", 0x3d9950, 0x3db234, 0x3db84c));
                    imports.Add(new ImportHook("PzreFeedNativeUi", 0x2b13d0,
                        0x57fc22, 0x5802fd, 0x58052a, 0x5807a9, 0x5807e7, 0x580877, 0x585215, 0x1a0a36));
                    imports.Add(new ImportHook("PzreDe755Play", 0x384680, 0x34de5c));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x2c6290, 0x3481f6));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x16e0a0, 0x46e77c));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x602530, 0x348205, 0x46e804));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x602530, 0x56b0b7, 0x56bee4, 0x57ad21));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x5fa540, 0x5f61c8, 0x602748, 0x611777, 0x5a4e06));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x5fa540, 0x608364));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x5fb940, 0x5ff19f));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7cf93c, 0x5fdf44));
                }
                if (layout == "ef4deb575")
                {
                    imports.Add(new ImportHook("PzreReadLoot", 0x707e70, 0x66f493));
                    imports.Add(new ImportHook("PzreEf4CharacterPreview", 0x70dd40, 0x721c04));
                    imports.Add(new ImportHook("PzreEf4PrepareModelPreviewUi", 0x248e40, 0x673492));
                    imports.Add(new ImportHook("PzreEf4RecordModelPreviews", 0x762230, 0x77b9cb));
                    imports.Add(new ImportHook("PzreEf4AdvanceModelPreview", 0x115d80, 0x70e16e));
                    imports.Add(new ImportHook("PzreEf4PoseModelPreview", 0x28e230, 0x70e179));
                    imports.Add(new ImportHook("PzreTownFrame", 0x19e360, 0x14d31c));
                    imports.Add(new ImportHook("PzrePerspectiveTownRecord", 0x781ce0, 0x77b80c));
                    imports.Add(new ImportHook("PzreReadTownChunk", 0x1a8050, 0x1a7043));
                    imports.Add(new ImportHook("PzreClearNativeIslands", 0x58ad90, 0x9e988, 0x586e4f));
                    imports.Add(new ImportHook("PzreProtectLocalSurvivorDraw", 0x77c260, 0x14d5b8, 0x14d640));
                    imports.Add(new ImportHook("PzreEf4DrawPlayerEquipment", 0x637d00, 0x14d6f2));
                    imports.Add(new ImportHook("PzreEf4DrawPlayerHandBag", 0x2824f0, 0x2819f8, 0x281a73));
                    imports.Add(new ImportHook("PzreSurvivorDrawPass", 0x152710, 0x14d7ce));
                    imports.Add(new ImportHook("PzreNativeItemMove", 0x5a26f0, 0x5b095e));
                    imports.Add(new ImportHook("PzreNativeCraftPrepare", 0x66e90, 0x5ae4ea));
                    imports.Add(new ImportHook("PzreNativeCraftStart", 0x645e0, 0x5aba50));
                    imports.Add(ImportHook.TailJump("PzreNativeCraftFinish", 0x68490, 0x5afd0d));
                    imports.Add(new ImportHook("PzreNativeCraftFinishMatch", 0x61360, 0x685f7));
                    imports.Add(new ImportHook("PzreNativeCraftInterrupt", 0x5aaf20,
                        new[] { 0x527bc2, 0x5ab725, 0x756edf }, new[] { 0x160447 }));
                    imports.Add(new ImportHook("PzreAccessoryCollectTorch", 0x694930, 0x68e381, 0x68e38f, 0x68e3e2));
                    imports.Add(ImportHook.TailJump("PzreAccessoryFireReport", 0x607a30, 0x748879));
                    imports.Add(new ImportHook("PzreAccessoryShotSound", 0x101fb0, 0x607f6f));
                    imports.Add(new ImportHook("PzreAccessoryShotNoise", 0x1ee5b0, 0x607e3e));
                    imports.Add(ImportHook.TailJump("PzreZombieChooseState", 0x4f29c0, 0x4ea1ae));
                    imports.Add(new ImportHook("PzreZombieBiteContact", 0x4f86b0, 0x4f7f85));
                    imports.Add(new ImportHook("PzreEf4StepZombies", 0x4e0c40, 0x14c339, 0x5bd383));
                    imports.Add(new ImportHook("PzreEf4ThinkZombie", 0x4e7130, 0x520fc3, 0x521296));
                    imports.Add(new ImportHook("PzreEf4StepLocalPlayer", 0x53de60, 0x14be4d));
                    imports.Add(new ImportHook("PzreEf4StepPlayerVertical", 0x163e20, 0x53e569));
                    imports.Add(new ImportHook("PzreEf4CommitPlayerMotion", 0x1a0420, 0x53e638));
                    imports.Add(new ImportHook("PzreEf4SyncActorAnimation", 0x53a660, 0x53e64b));
                    AddEf4AnimationRows(imports);
                    imports.Add(ImportHook.TailJump("PzreFishSchoolSplash", 0x61a3f0, 0x61a7b7));
                    imports.Add(new ImportHook("PzreDe755Play", 0x14ae70, 0x6731ff));
                    imports.Add(new ImportHook("PzreDe755PlayLoop", 0x54c390, 0x66d67f));
                    imports.Add(new ImportHook("PzreDe755HeadlessFrame", 0x21e960, 0x583b04));
                    imports.Add(new ImportHook("PzreEf4CreateWorld", 0x2b65c0, 0x31d3e0, 0x531f5b, 0x534cc3, 0x535d6a));
                    imports.Add(new ImportHook("PzreEf4LoadWorld", 0x6b9f30, 0x31d648, 0x6aa458, 0x535aee, 0x535c13));
                    imports.Add(new ImportHook("PzreEf4GraphicalTick", 0x1fb1b0, 0x14c1b1));
                    imports.Add(new ImportHook("PzreEf4HeadlessTick", 0x2e1520, 0x5864f8));
                    imports.Add(new ImportHook("PzreEf4FlushOnWorldExit", 0x6b6300, 0x6b64c5));
                    imports.Add(new ImportHook("PzreDe755SaveAndLeave", 0x6b6490, 0x66d68e, 0x583b8c));
                    imports.Add(new ImportHook("PzreDe755SaveAndReturnToMenu", 0x6b6490, 0x31fb47, 0x3208e4, 0x32ef11));
                    imports.Add(new ImportHook("PzreSetNewWorldSave", 0x6af3a0, 0x6aa668, 0x6b6528, 0x6c3a67, 0x534cd6));
                    imports.Add(new ImportHook("PzreSetLoadedWorldSave", 0x6af3a0, 0x6baf74));
                    imports.Add(new ImportHook("PzreCaptureWorldSave", 0x6af8a0, 0x6b2baf));
                    imports.Add(new ImportHook("PzreCommitWorldSave", 0x7890be, 0x6b1964));
                    imports.Add(new ImportHook("PzreNativeCraftCreateItem", 0x5a1a70,
                        0x85543, 0x6c4fd, 0x6603c, 0x71174, 0x61598e, 0x615ae9, 0x74f07a, 0x74f192, 0x74f266));
                    imports.Add(new ImportHook("PzreNativeCraftAppend", 0x1497e0, 0x63be6));
                }
                byte[] eightEImage = PatchImage(original, imports);
                PatchWorldMapGpuArena(eightEImage, (layout == "1b6561cfb" || layout == "c7d4c2dc2") ? 64 : 256);
                if (layout == "1b6561cfb")
                    PatchMegaMapChunkStride(eightEImage);
                return eightEImage;
            }
            var hooks = new List<ImportHook>();
            if (version == 2)
                hooks.Add(new ImportHook("PzreLoadItems", 0x3f3bf0, 0xb1129));
            else
                hooks.Add(new ImportHook("PzreReadLoot", ReadFile, ReadLootCall));
            if (version >= 4)
            {
                hooks.Add(new ImportHook("PzreOpenWardrobe", OpenZdf, 0x347a4, 0x54948));
                hooks.Add(new ImportHook("PzreFinishMainMenu", 0x7424f0, 0x2ebaeb));
            }
            if (version >= 5)
                hooks.Add(new ImportHook("PzreCharacterPreview", 0x1e8d50, 0x1fcc14));
            if (version >= 6)
                hooks.Add(new ImportHook("PzreCharacterAppearance", 0x203af0, 0x1fc383));
            if (version >= 7)
            {
                hooks.Add(new ImportHook("PzreTownFrame", 0x6e0ba0, 0x312144));
                hooks.Add(new ImportHook("PzreReadTownChunk", 0x6ef640, 0x6ee6a3));
            }
            if (version >= 8 && version < 10)
                hooks.Add(new ImportHook("PzreSimulationFrame", 0x463c50, 0xb79da, 0x3e6f94));
            if (version >= 9)
            {
                var reads = new List<int> { 0x5e0c8e, 0x5e6aab, 0x85310, 0x3e852c, 0x3b6686 };
                if (version >= 11)
                    reads.Add(0x3f3c8d);
                hooks.Add(new ImportHook("PzreReadBakedAsset", ReadFile, reads.ToArray()));
            }
            if (version >= 10)
            {
                hooks.Add(new ImportHook("PzreSimulationFrame", 0x463c50, 0xb79da));
                hooks.Add(new ImportHook("PzreHeadlessSimulationFrame", 0x463c50, 0x3e6f94));
            }
            if (version >= 11)
                hooks.Add(new ImportHook("PzreLoadItemAtlas", 0x62de20, 0x3f86bb));
            if (version >= 12)
            {
                hooks.Add(new ImportHook("PzreSetNewWorldSave", 0x1234f0, 0x11e878, 0x12aed8, 0x2ba0f6));
                hooks.Add(new ImportHook("PzreSetLoadedWorldSave", 0x1234f0, 0x12f3a4));
                hooks.Add(new ImportHook("PzreCaptureWorldSave", 0x1239f0, 0x126f0f));
                hooks.Add(new ImportHook("PzreCommitWorldSave", 0x7612a6, 0x1263e4));
            }
            byte[] image = PatchImage(original, hooks);
            PatchWorldMapGpuArena(image, 256);
            return image;
        }

        // Raises PZ:RE's two worldmap.odin staging arenas from 10 MiB (0x00A00000).
        // Size alone never fixed the Bryansk panic: 64 MiB and then 256 MiB both overflowed in one frame.
        // On 1b6561cfb PzreWorldMapDrawQuads skips what does not fit, so 64 MiB each is enough there and
        // the arenas no longer hold half a gigabyte. The other builds have no such hook and keep 256 MiB.
        private static void PatchWorldMapGpuArena(byte[] image, int megabytes)
        {
            // Signature: 48 8D 0D <disp32> BA 00 00 A0 00 45 31 C0 49 89 F9 E8
            int limit = Math.Min(image.Length - 19, 0x900000);
            for (int i = 0x1000; i < limit; i++)
            {
                if (image[i] == 0x48 && image[i + 1] == 0x8D && image[i + 2] == 0x0D &&
                    image[i + 7] == 0xBA && image[i + 8] == 0x00 && image[i + 9] == 0x00 &&
                    image[i + 10] == 0xA0 && image[i + 11] == 0x00 &&
                    image[i + 12] == 0x45 && image[i + 13] == 0x31 && image[i + 14] == 0xC0 &&
                    image[i + 15] == 0x49 && image[i + 16] == 0x89 && image[i + 17] == 0xF9 &&
                    image[i + 18] == 0xE8)
                {
                    // Replace the 10 MiB immediate of mov edx with the new size.
                    Buffer.BlockCopy(BitConverter.GetBytes(megabytes << 20), 0, image, i + 8, 4);
                }
                else if (image[i] == 0xBA && image[i + 1] == 0x00 && image[i + 2] == 0x00 &&
                    image[i + 3] == 0xA0 && image[i + 4] == 0x00 &&
                    image[i + 5] == 0x41 && image[i + 6] == 0xB8 && image[i + 7] == 0x00 &&
                    image[i + 8] == 0x00 && image[i + 9] == 0x00 && image[i + 10] == 0x08 &&
                    image[i + 11] == 0x45 && image[i + 12] == 0x31 && image[i + 13] == 0xC9 &&
                    image[i + 14] == 0xE8)
                {
                    // c7d4c2dc2 worldmap arena allocation (mov edx, 10 MiB; mov r8d, 0x8000000; xor r9d, r9d; call).
                    Buffer.BlockCopy(BitConverter.GetBytes(megabytes << 20), 0, image, i + 1, 4);
                }
            }
        }

        // Extends PZ:RE 1b6561cfb's signed 32-bit town chunk_key stride from 2^13 = 8,192 chunks (256 cells / 65,536 tiles)
        // to 2^15 = 32,768 chunks (1,024 x 2,048 cells / 262,144 x 524,288 tiles) so mega-maps like 412x356 Bryansk_Ultimate
        // do not hit the black cut-off wall at X = 65,536 (cell 256).
        // All-or-nothing: every single expected instruction byte is verified before any byte is modified.
        private static void PatchMegaMapChunkStride(byte[] image)
        {
            // PE .text: VA = 0x1000, Raw = 0x400 -> rawOffset = rva - 0xC00
            const int delta = 0xC00;
            var patches = new[]
            {
                // 12 pack sites: shl reg, 0x0d -> shl reg, 0x0f
                new { Rva = 0x53F89E, Expect = new byte[] { 0x41, 0xC1, 0xE6, 0x0D }, Replace = new byte[] { 0x41, 0xC1, 0xE6, 0x0F } },
                new { Rva = 0x53FFD5, Expect = new byte[] { 0x41, 0xC1, 0xE6, 0x0D }, Replace = new byte[] { 0x41, 0xC1, 0xE6, 0x0F } },
                new { Rva = 0x540E16, Expect = new byte[] { 0xC1, 0xE0, 0x0D }, Replace = new byte[] { 0xC1, 0xE0, 0x0F } },
                new { Rva = 0x540EB2, Expect = new byte[] { 0xC1, 0xE0, 0x0D }, Replace = new byte[] { 0xC1, 0xE0, 0x0F } },
                new { Rva = 0x541CFC, Expect = new byte[] { 0xC1, 0xE0, 0x0D }, Replace = new byte[] { 0xC1, 0xE0, 0x0F } },
                new { Rva = 0x5429F7, Expect = new byte[] { 0xC1, 0xE5, 0x0D }, Replace = new byte[] { 0xC1, 0xE5, 0x0F } },
                new { Rva = 0x542E8E, Expect = new byte[] { 0xC1, 0xE0, 0x0D }, Replace = new byte[] { 0xC1, 0xE0, 0x0F } },
                new { Rva = 0x545568, Expect = new byte[] { 0xC1, 0xE2, 0x0D }, Replace = new byte[] { 0xC1, 0xE2, 0x0F } },
                new { Rva = 0x545F34, Expect = new byte[] { 0xC1, 0xE0, 0x0D }, Replace = new byte[] { 0xC1, 0xE0, 0x0F } },
                new { Rva = 0x54D760, Expect = new byte[] { 0xC1, 0xE2, 0x0D }, Replace = new byte[] { 0xC1, 0xE2, 0x0F } },
                new { Rva = 0x5570E9, Expect = new byte[] { 0xC1, 0xE0, 0x0D }, Replace = new byte[] { 0xC1, 0xE0, 0x0F } },
                new { Rva = 0x55FCEC, Expect = new byte[] { 0x41, 0xC1, 0xE7, 0x0D }, Replace = new byte[] { 0x41, 0xC1, 0xE7, 0x0F } },

                // 3 row-stride constants: +0x2000 -> +0x8000, -(0x2000+1)=0xFFFFDFFF -> -(0x8000+1)=0xFFFF7FFF
                new { Rva = 0x53F8E0, Expect = new byte[] { 0x49, 0x81, 0xC6, 0x00, 0x20, 0x00, 0x00 }, Replace = new byte[] { 0x49, 0x81, 0xC6, 0x00, 0x80, 0x00, 0x00 } },
                new { Rva = 0x53FFE2, Expect = new byte[] { 0x41, 0x81, 0xC6, 0xFF, 0xDF, 0xFF, 0xFF }, Replace = new byte[] { 0x41, 0x81, 0xC6, 0xFF, 0x7F, 0xFF, 0xFF } },
                new { Rva = 0x53FFF0, Expect = new byte[] { 0x49, 0x81, 0xC6, 0x00, 0x20, 0x00, 0x00 }, Replace = new byte[] { 0x49, 0x81, 0xC6, 0x00, 0x80, 0x00, 0x00 } },

                // Unpack site 1 (fn 0x5405E0 @ 0x540935): 0x1FFF -> 0x7FFF, sar 13 -> 15, 0xFFFFE000 -> 0xFFFF8000
                new { Rva = 0x540935, Expect = new byte[] { 0x41, 0x8D, 0x84, 0x24, 0xFF, 0x1F, 0x00, 0x00 }, Replace = new byte[] { 0x41, 0x8D, 0x84, 0x24, 0xFF, 0x7F, 0x00, 0x00 } },
                new { Rva = 0x540946, Expect = new byte[] { 0xC1, 0xF9, 0x0D }, Replace = new byte[] { 0xC1, 0xF9, 0x0F } },
                new { Rva = 0x540949, Expect = new byte[] { 0x25, 0x00, 0xE0, 0xFF, 0xFF }, Replace = new byte[] { 0x25, 0x00, 0x80, 0xFF, 0xFF } },

                // Unpack site 2 (fn 0x5405E0 @ 0x540A44)
                new { Rva = 0x540A44, Expect = new byte[] { 0x8D, 0x88, 0xFF, 0x1F, 0x00, 0x00 }, Replace = new byte[] { 0x8D, 0x88, 0xFF, 0x7F, 0x00, 0x00 } },
                new { Rva = 0x540A51, Expect = new byte[] { 0xC1, 0xFA, 0x0D }, Replace = new byte[] { 0xC1, 0xFA, 0x0F } },
                new { Rva = 0x540A54, Expect = new byte[] { 0x81, 0xE1, 0x00, 0xE0, 0xFF, 0xFF }, Replace = new byte[] { 0x81, 0xE1, 0x00, 0x80, 0xFF, 0xFF } },

                // Unpack site 3 (fn 0x544B10 @ 0x544F20)
                new { Rva = 0x544F20, Expect = new byte[] { 0x8D, 0x8A, 0xFF, 0x1F, 0x00, 0x00 }, Replace = new byte[] { 0x8D, 0x8A, 0xFF, 0x7F, 0x00, 0x00 } },
                new { Rva = 0x544F2D, Expect = new byte[] { 0xC1, 0xF8, 0x0D }, Replace = new byte[] { 0xC1, 0xF8, 0x0F } },
                new { Rva = 0x544F30, Expect = new byte[] { 0x81, 0xE1, 0x00, 0xE0, 0xFF, 0x1F }, Replace = new byte[] { 0x81, 0xE1, 0x00, 0x80, 0xFF, 0x7F } },

                // Unpack site 4 (chunk_unkey @ 0x54D770)
                new { Rva = 0x54D770, Expect = new byte[] { 0x8D, 0x81, 0xFF, 0x1F, 0x00, 0x00 }, Replace = new byte[] { 0x8D, 0x81, 0xFF, 0x7F, 0x00, 0x00 } },
                new { Rva = 0x54D77D, Expect = new byte[] { 0x81, 0xE2, 0x00, 0xE0, 0xFF, 0xFF }, Replace = new byte[] { 0x81, 0xE2, 0x00, 0x80, 0xFF, 0xFF } },
                new { Rva = 0x54D785, Expect = new byte[] { 0xC1, 0xF8, 0x0D }, Replace = new byte[] { 0xC1, 0xF8, 0x0F } },

                // Unpack site 5 (spatial chunk-bucket query @ 0x675FC0, pairs with call 0x54D760 @ 0x67621A)
                new { Rva = 0x6760E2, Expect = new byte[] { 0xC1, 0xF9, 0x0D }, Replace = new byte[] { 0xC1, 0xF9, 0x0F } },
                new { Rva = 0x6760E9, Expect = new byte[] { 0x41, 0x81, 0xE0, 0xFF, 0x1F, 0x00, 0x00 }, Replace = new byte[] { 0x41, 0x81, 0xE0, 0xFF, 0x7F, 0x00, 0x00 } },

                // Missed unpack: tile >> 3 then and 0x1FFF. Leaving the 13-bit mask aliases chunks past X/Y 65,536.
                new { Rva = 0x549DC8, Expect = new byte[] { 0x25, 0xFF, 0x1F, 0x00, 0x00 }, Replace = new byte[] { 0x25, 0xFF, 0x7F, 0x00, 0x00 } },

                // 3 LLVM-folded pack sites: (tile_y >> 3) << 13 folded into (tile_y & -8) << 10 -> << 12
                // 0x557625 and 0x557899 are inside the 0x54FD20 roof/upper-floor hiding solver!
                new { Rva = 0x54FBF6, Expect = new byte[] { 0xC1, 0xE7, 0x0A }, Replace = new byte[] { 0xC1, 0xE7, 0x0C } },
                new { Rva = 0x557625, Expect = new byte[] { 0xC1, 0xE1, 0x0A }, Replace = new byte[] { 0xC1, 0xE1, 0x0C } },
                new { Rva = 0x557899, Expect = new byte[] { 0xC1, 0xE1, 0x0A }, Replace = new byte[] { 0xC1, 0xE1, 0x0C } },
            };

            foreach (var p in patches)
            {
                int off = p.Rva - delta;
                if (off < 0 || off + p.Expect.Length > image.Length)
                    return;
                for (int j = 0; j < p.Expect.Length; j++)
                    if (image[off + j] != p.Expect[j])
                        return;
            }
            foreach (var p in patches)
            {
                int off = p.Rva - delta;
                Buffer.BlockCopy(p.Replace, 0, image, off, p.Replace.Length);
            }
        }

        private static byte[] PatchImage(byte[] original, List<ImportHook> hooks)
        {
            int coff = I32(original, 0x3c) + 4;
            int optional = coff + 20;
            int count = BitConverter.ToUInt16(original, coff + 2);
            int sections = optional + BitConverter.ToUInt16(original, coff + 16);
            int fileAlignment = I32(original, optional + 36);
            int sectionAlignment = I32(original, optional + 32);
            int sectionHeaders = sections + count * 40;
            if (sectionHeaders + 80 > I32(original, optional + 60))
                throw new InvalidDataException("The fork PE has no room for the two runtime section headers.");

            int imports = optional + 112 + 8;
            int oldImports = Offset(original, sections, count, I32(original, imports));
            int descriptors = 0;
            while (I32(original, oldImports + descriptors + 12) != 0)
                descriptors += 20;
            int importBytes = descriptors + 40;
            int libraryName = importBytes;
            int hintStart = libraryName + DllName.Length + 1;
            int lookup = Align(hintStart + hooks.Sum(hook => 2 + hook.Name.Length + 1), 8);
            int tableSize = (hooks.Count + 1) * 8;
            int iat = lookup + tableSize;
            int dataBytes = iat + tableSize;
            const int stubSize = 6;
            int stubBytes = stubSize * hooks.Count;

            int dataRva = I32(original, optional + 56);
            int stubRva = Align(dataRva + dataBytes, sectionAlignment);
            int dataRaw = Align(original.Length, fileAlignment);
            int stubRaw = Align(dataRaw + dataBytes, fileAlignment);
            int fileEnd = Align(stubRaw + stubBytes, fileAlignment);
            var image = new byte[fileEnd];
            Buffer.BlockCopy(original, 0, image, 0, original.Length);

            Buffer.BlockCopy(original, oldImports, image, dataRaw, descriptors);
            Write32(image, dataRaw + descriptors, dataRva + lookup);
            Write32(image, dataRaw + descriptors + 12, dataRva + libraryName);
            Write32(image, dataRaw + descriptors + 16, dataRva + iat);
            WriteAscii(image, dataRaw + libraryName, DllName);
            int hint = hintStart;
            for (int index = 0; index < hooks.Count; index++)
            {
                var hook = hooks[index];
                int entry = index * 8;
                int stub = index * stubSize;
                WriteAscii(image, dataRaw + hint + 2, hook.Name);
                Write32(image, dataRaw + lookup + entry, dataRva + hint);
                Write32(image, dataRaw + iat + entry, dataRva + hint);
                hint += 2 + hook.Name.Length + 1;
                image[stubRaw + stub] = 0xff;
                image[stubRaw + stub + 1] = 0x25;
                Write32(image, stubRaw + stub + 2, dataRva + iat + entry - (stubRva + stub + stubSize));
                foreach (int callRva in hook.Calls.Concat(hook.TailJumps))
                {
                    int call = Offset(original, sections, count, callRva);
                    if (hook.Indirect)
                    {
                        if (original[call] != 0xFF || (original[call + 1] != 0x15 && original[call + 1] != 0x25) ||
                            (long)callRva + 6 + I32(original, call + 2) != hook.Target)
                            throw new InvalidDataException("The import call does not match the hooked file or event import.");
                        Write32(image, call + 2, dataRva + iat + entry - (callRva + 6));
                    }
                    else
                    {
                        byte opcode = hook.TailJumps.Contains(callRva) ? (byte)0xe9 : (byte)0xe8;
                        if (original[call] != opcode || callRva + 5 + I32(original, call + 1) != hook.Target)
                            throw new InvalidDataException("The branch does not match the verified native hook for " + hook.Name + ".");
                        Write32(image, call + 1, stubRva + stub - (callRva + 5));
                    }
                }
                foreach (var rewrite in hook.Rewrites)
                    rewrite.Apply(image, sections, count, stubRva + stub);
            }

            WriteSection(image, sectionHeaders, ".pzimp", dataBytes, dataRva, stubRaw - dataRaw, dataRaw, unchecked((int)0xc0000040));
            WriteSection(image, sectionHeaders + 40, ".pzboot", stubBytes, stubRva, fileEnd - stubRaw, stubRaw, 0x60000020);
            Buffer.BlockCopy(BitConverter.GetBytes((ushort)(count + 2)), 0, image, coff + 2, 2);
            Write32(image, optional + 4, I32(original, optional + 4) + fileEnd - stubRaw);
            Write32(image, optional + 8, I32(original, optional + 8) + stubRaw - dataRaw);
            Write32(image, optional + 56, Align(stubRva + stubBytes, sectionAlignment));
            Write32(image, optional + 64, 0);
            Write32(image, imports, dataRva);
            Write32(image, imports + 4, importBytes);
            return image;
        }

        private static int Offset(byte[] image, int sections, int count, int rva)
        {
            for (int i = 0; i < count; i++)
            {
                int header = sections + i * 40;
                int start = I32(image, header + 12);
                if (rva >= start && rva - start < I32(image, header + 16))
                    return I32(image, header + 20) + rva - start;
            }
            throw new InvalidDataException("The expected fork RVA is not file-backed.");
        }

        private static void WriteSection(byte[] image, int header, string name, int length, int rva, int rawLength,
            int raw, int characteristics)
        {
            WriteAscii(image, header, name);
            Write32(image, header + 8, length);
            Write32(image, header + 12, rva);
            Write32(image, header + 16, rawLength);
            Write32(image, header + 20, raw);
            Write32(image, header + 36, characteristics);
        }

        private static int Align(int value, int alignment)
        {
            return (value + alignment - 1) & ~(alignment - 1);
        }

        private static int I32(byte[] data, int offset) { return BitConverter.ToInt32(data, offset); }

        private static void Write32(byte[] image, int offset, int value)
        {
            Buffer.BlockCopy(BitConverter.GetBytes(value), 0, image, offset, 4);
        }

        private static void WriteAscii(byte[] image, int offset, string value)
        {
            Encoding.ASCII.GetBytes(value, 0, value.Length, image, offset);
        }
    }
}
