using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace PzreWorkshopBridge
{
    internal sealed class LuaAsset
    {
        public string Path { get; set; }
        public string Module { get; set; }
        public int Phase { get; set; }
    }

    internal sealed class WorkshopMod
    {
        public string Id { get; set; }
        public string Name { get; set; }
        public string WorkshopId { get; set; }
        public bool WorkshopDraft { get; set; }
        public string Folder { get; set; }
        public string Manifest { get; set; }
        public string ContentVersion { get; set; }
        public string VersionMin { get; set; }
        public string VersionMax { get; set; }
        public string[] Requires { get; set; }
        public string[] LoadModAfter { get; set; }
        public string[] LoadModBefore { get; set; }
        public string[] JavaLoaders { get; set; }
        public string[] JavaArchives { get; set; }
        public string[] BridgeJavaArchives { get; set; }
        public string[] FjlJavaArchives { get; set; }
        public bool ZombieBuddyCandidate { get; set; }
        public string ZombieBuddyArchive { get; set; }
        public string ZombieBuddyPackage { get; set; }
        internal string ZombieBuddySkipReason { get; set; }
        public LuaAsset[] LuaSources { get; set; }
        public int LuaFiles { get; set; }
        public string Status { get; set; }
        public string RuntimeBlocker { get; set; }
        public string Detail { get; set; }
        public List<ItemWeight> Changes { get; set; }
        internal KeyValuePair<string, string>[] CraftingSources { get; set; }
        internal KeyValuePair<string, string>[] ItemSources { get; set; }
        internal KeyValuePair<string, string>[] SoundSources { get; set; }
        internal KeyValuePair<string, string>[] VehicleSources { get; set; }
        internal KeyValuePair<string, string>[] TileSources { get; set; }
        internal KeyValuePair<string, string>[] WardrobeSources { get; set; }
        internal KeyValuePair<string, string>[] AnimationSources { get; set; }

        public bool Supported { get { return Status == "Ready" || Status == "Metadata only" || Status == "Lua startup candidate"; } }

        internal static bool CanTryRuntime(WorkshopMod mod)
        {
            if (mod.Status == "Wrong stock build" || mod.Status == "Duplicate mod ID")
                return false;
            if (mod.Status == "Legacy Java candidate")
                return true;
            if (mod.Status == "Lua with Java unavailable")
                return true;
            if (mod.JavaLoaders.Length > 0)
                return false;
            if (mod.JavaArchives.Length != mod.BridgeJavaArchives.Length ||
                (mod.Status == "Needs JVM" && mod.BridgeJavaArchives.Length == 0))
                return false;
            return mod.Status == "Metadata only" || mod.Status == "Sandbox options" ||
                mod.LuaSources.Length > 0 || mod.BridgeJavaArchives.Length > 0 ||
                mod.CraftingSources.Length > 0 || mod.SoundSources.Length > 0 || mod.TileSources.Length > 0 ||
                mod.AnimationSources.Length > 0 ||
                mod.WardrobeSources.Any(file => WardrobeBake.IsVisualInput(file.Key)) ||
                mod.VehicleSources.Any(file => VehicleBake.IsVehicleMedia(file.Key));
        }
    }

    internal sealed class Catalog
    {
        internal static bool IsJavaProviderId(string id)
        {
            return id.Equals("ZombieBuddy", StringComparison.OrdinalIgnoreCase) ||
                id.Equals("FJL", StringComparison.OrdinalIgnoreCase) ||
                id.Equals("FadedJavaLoader", StringComparison.OrdinalIgnoreCase);
        }
        private static readonly Regex LibraryPath = new Regex(@"^\s*""path""\s+""((?:\\.|[^""\\])*)""", RegexOptions.Multiline);
        private static readonly Regex VersionPattern = new Regex(@"^([0-9]+)(?:\.([0-9]+)(?:\.([0-9]+))?)?$");
        private static readonly Regex WorkshopIdPattern = new Regex(@"^[0-9]+$");
        private static readonly Regex NumberedZombieBuddyJar = new Regex(@"\AjavaJarFile[0-9]+\z", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        private static readonly StringComparer PathComparer = StringComparer.OrdinalIgnoreCase;
        private static readonly string[] StartupLuaRoots = { @"media\lua\shared\", @"media\lua\client\", @"media\lua\server\" };

        public string StockVersion { get; set; }
        public string[] WorkshopRoots { get; set; }
        public List<WorkshopMod> Mods { get; set; }
        public List<string> Warnings { get; set; }
        internal string[] SteamRoots { get; private set; }

        internal static Catalog Scan(string version, string steam, IEnumerable<string> workshop,
            IEnumerable<string> local)
        {
            var target = ParseBuild(version);
            if (target == null || target.Major != 42)
                throw new ArgumentException("Enter a stock Build 42 version, such as 42.22.");

            var result = new Catalog {
                StockVersion = version,
                WorkshopRoots = workshop.Select(Path.GetFullPath).Distinct(PathComparer).ToArray(),
                Mods = new List<WorkshopMod>(),
                Warnings = new List<string>()
            };
            result.SteamRoots = SteamLibraries(steam, result.Warnings).ToArray();
            if (result.WorkshopRoots.Length == 0)
                result.WorkshopRoots = result.SteamRoots
                    .Select(root => Path.Combine(root, "steamapps", "workshop", "content", "108600"))
                    .Where(Directory.Exists).ToArray();

            foreach (string root in result.WorkshopRoots)
            {
                foreach (string item in result.Directories(root))
                {
                    string id = Path.GetFileName(item);
                    if (!WorkshopIdPattern.IsMatch(id))
                        continue;
                    string mods = Path.Combine(item, "mods");
                    int previousMods = result.Mods.Count;
                    int previousWarnings = result.Warnings.Count;
                    foreach (string folder in result.Directories(mods))
                        result.AddMod(folder, id, target);
                    if (result.Mods.Count == previousMods && result.Warnings.Count == previousWarnings)
                        result.Warnings.Add("Workshop " + id + " has no mod.info in a recognized mod folder.");
                }
            }

            foreach (string root in local.Select(Path.GetFullPath).Distinct(PathComparer))
                foreach (string folder in result.Directories(root))
                    result.AddMod(folder, null, target);

            var keptMods = new List<WorkshopMod>();
            foreach (var group in result.Mods.GroupBy(mod => mod.Id, StringComparer.Ordinal))
            {
                WorkshopMod choice = group.OrderByDescending(WorkshopMod.CanTryRuntime).ThenByDescending(SourceRank).ThenByDescending(mod =>
                {
                    try { return File.GetLastWriteTimeUtc(mod.Manifest); }
                    catch (IOException) { return DateTime.MinValue; }
                }).First();
                foreach (WorkshopMod extra in group)
                {
                    if (ReferenceEquals(extra, choice))
                        continue;
                    result.Warnings.Add(choice.Id + " is also at " + extra.Folder + ". Using " + choice.Folder + ".");
                }
                keptMods.Add(choice);
            }
            result.Mods = keptMods.OrderBy(mod => mod.Name, PathComparer).ThenBy(mod => mod.Folder, PathComparer).ToList();
            // Reuse launch resolution, including the embedded loader exceptions.
            // Report incompatible dependencies before the user starts a lengthy bake.
            var byId = result.Mods.ToLookup(mod => mod.Id, StringComparer.Ordinal);
            var complete = new HashSet<string>(StringComparer.Ordinal);
            var resolved = new List<WorkshopMod>();
            foreach (var mod in result.Mods.Where(WorkshopMod.CanTryRuntime))
            {
                try
                {
                    Visit(mod.Id, byId, new HashSet<string>(StringComparer.Ordinal), complete, resolved,
                        "Selection", WorkshopMod.CanTryRuntime, true);
                }
                catch (InvalidOperationException error)
                {
                    mod.RuntimeBlocker = error.Message;
                }
            }
            return result;
        }

        internal IEnumerable<string> StockFolders()
        {
            return SteamRoots.Select(library => Path.Combine(library, "steamapps", "common", "ProjectZomboid"));
        }

        internal static IEnumerable<string> SteamLibraries(string steam, List<string> warnings)
        {
            var installations = new List<string>();
            if (!string.IsNullOrWhiteSpace(steam))
                installations.Add(Path.GetFullPath(steam));
            else
            {
                installations.Add(SteamRegistry(Registry.CurrentUser, @"Software\Valve\Steam", "SteamPath"));
                installations.Add(SteamRegistry(Registry.LocalMachine, @"SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath"));
                installations.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Steam"));
            }

            var roots = new HashSet<string>(PathComparer);
            foreach (string installation in installations.Where(path => !string.IsNullOrWhiteSpace(path)).Distinct(PathComparer))
            {
                roots.Add(Path.GetFullPath(installation));
                string vdf = Path.Combine(installation, "steamapps", "libraryfolders.vdf");
                if (!File.Exists(vdf))
                    continue;
                try
                {
                    foreach (Match match in LibraryPath.Matches(File.ReadAllText(vdf)))
                    {
                        string path = match.Groups[1].Value.Replace(@"\\", @"\").Replace("\\\"", "\"");
                        if (Path.IsPathRooted(path))
                            roots.Add(Path.GetFullPath(path));
                    }
                }
                catch (Exception error)
                {
                    if (!(error is IOException || error is UnauthorizedAccessException || error is ArgumentException))
                        throw;
                    warnings.Add(vdf + " — " + error.Message);
                }
            }
            return roots.OrderBy(path => path, PathComparer);
        }

        private static string SteamRegistry(RegistryKey hive, string path, string name)
        {
            try
            {
                using (var key = hive.OpenSubKey(path))
                    return key == null ? null : key.GetValue(name) as string;
            }
            catch (SecurityException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
            catch (IOException) { return null; }
        }

        private IEnumerable<string> Directories(string path)
        {
            try
            {
                return Directory.Exists(path) ? Directory.GetDirectories(path) : new string[0];
            }
            catch (Exception error)
            {
                if (!(error is IOException || error is UnauthorizedAccessException))
                    throw;
                Warnings.Add(path + " — " + error.Message);
                return new string[0];
            }
        }

        private void AddMod(string folder, string workshopId, Version target)
        {
            try
            {
                var mod = ReadMod(folder, workshopId, target);
                if (mod != null)
                    Mods.Add(mod);
            }
            catch (Exception error)
            {
                if (!(error is IOException || error is UnauthorizedAccessException || error is ArgumentException ||
                    error is InvalidDataException))
                    throw;
                Warnings.Add(folder + " — " + error.Message);
            }
        }

        private static WorkshopMod ReadMod(string folder, string workshopId, Version target)
        {
            var branches = Directory.GetDirectories(folder)
                .Select(path => new { Path = path, Name = Path.GetFileName(path), Version = ParseBuild(Path.GetFileName(path)) })
                .Where(branch => branch.Version != null && branch.Version.Major == 42)
                .OrderByDescending(branch => branch.Version).ThenByDescending(branch => branch.Name.Length)
                .ThenBy(branch => branch.Name, StringComparer.Ordinal).ToArray();
            var branchMatch = branches.FirstOrDefault(branch => branch.Version <= target);
            string common = Path.Combine(folder, "common");
            string branchManifest = branchMatch == null ? null : Path.Combine(branchMatch.Path, "mod.info");
            string commonManifest = Path.Combine(common, "mod.info");
            string rootManifest = Path.Combine(folder, "mod.info");
            // FJL's hybrid layout can keep mod.info at the root while its payload lives in 42/.
            string manifest = new[] { branchManifest, commonManifest, branchMatch == null ? null : rootManifest }
                .FirstOrDefault(File.Exists);
            bool unavailableLayout = manifest == null;
            if (unavailableLayout)
                manifest = branches.Select(branch => Path.Combine(branch.Path, "mod.info"))
                    .Concat(new[] { rootManifest }).FirstOrDefault(File.Exists);
            if (manifest == null)
                return null;

            var fields = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            if (File.Exists(commonManifest))
                foreach (var field in ReadManifest(commonManifest))
                    fields[field.Key] = field.Value;
            foreach (var field in ReadManifest(manifest))
                fields[field.Key] = field.Value;
            string id = Field(fields, "id");
            if (id.Length == 0)
                throw new InvalidDataException("mod.info is missing id.");
            string name = Field(fields, "name");
            var mod = new WorkshopMod {
                Id = id,
                Name = name.Length == 0 ? id : name,
                WorkshopId = workshopId,
                WorkshopDraft = workshopId == null && IsWorkshopDraft(folder),
                Folder = folder,
                Manifest = manifest,
                ContentVersion = branchMatch == null ? "common" : branchMatch.Name,
                VersionMin = Field(fields, "versionMin"),
                VersionMax = Field(fields, "versionMax"),
                Requires = ModIds(fields, "require"),
                LoadModAfter = ModIds(fields, "loadModAfter"),
                LoadModBefore = ModIds(fields, "loadModBefore"),
                JavaLoaders = new string[0],
                JavaArchives = new string[0],
                BridgeJavaArchives = new string[0],
                FjlJavaArchives = new string[0],
                LuaSources = new LuaAsset[0],
                CraftingSources = new KeyValuePair<string, string>[0],
                ItemSources = new KeyValuePair<string, string>[0],
                SoundSources = new KeyValuePair<string, string>[0],
                VehicleSources = new KeyValuePair<string, string>[0],
                TileSources = new KeyValuePair<string, string>[0],
                WardrobeSources = new KeyValuePair<string, string>[0],
                AnimationSources = new KeyValuePair<string, string>[0],
                Changes = new List<ItemWeight>()
            };
            if (unavailableLayout)
            {
                mod.ContentVersion = Path.GetDirectoryName(manifest) == folder ? "legacy" : Path.GetFileName(Path.GetDirectoryName(manifest));
                mod.Status = "Wrong stock build";
                mod.Detail = "No compatible Build 42 mod.info was found.";
                return mod;
            }

            var payload = new Dictionary<string, string>(PathComparer);
            ReadPayload(common, payload);
            if (branchMatch != null)
                ReadPayload(branchMatch.Path, payload);
            // A loader package may keep its Java artifacts outside its Build 42 media.
            ReadDirectory(folder, "java", payload, false);
            ReadRootBinaries(folder, payload, false);
            mod.CraftingSources = payload.Where(file => CraftingBake.IsInput(file.Key)).ToArray();
            mod.ItemSources = payload.Where(file => ItemBake.IsModInput(file.Key)).ToArray();
            mod.SoundSources = payload.Where(file => SoundBake.IsInput(file.Key)).ToArray();
            mod.VehicleSources = payload.Where(file => VehicleBake.IsInput(file.Key)).ToArray();
            mod.TileSources = payload.Where(file => TownTileBake.IsInput(file.Key)).ToArray();
            mod.WardrobeSources = payload.Where(file => WardrobeBake.IsInput(file.Key)).ToArray();
            mod.AnimationSources = payload.Where(file => AnimationBake.IsInput(file.Key)).ToArray();

            mod.LuaFiles = payload.Keys.Count(path => path.StartsWith(@"media\", StringComparison.OrdinalIgnoreCase) &&
                path.EndsWith(".lua", StringComparison.OrdinalIgnoreCase));
            mod.JavaArchives = payload.Where(file => file.Key.EndsWith(".jar", StringComparison.OrdinalIgnoreCase))
                .Select(file => file.Value).OrderBy(path => path, PathComparer).ToArray();
            mod.BridgeJavaArchives = mod.JavaArchives.Where(IsBridgeJar).ToArray();
            mod.FjlJavaArchives = mod.JavaArchives.Where(HasFjlManifest).ToArray();
            string zbJar = Field(fields, "javaJarFile").Replace('/', '\\');
            string zbPackage = Field(fields, "javaPkgName");
            bool numberedZombieBuddyJar = fields.Keys.Any(key => NumberedZombieBuddyJar.IsMatch(key));
            string zbArchive = null;
            if (zbJar.Length > 0 && zbPackage.Length > 0 && zbJar.EndsWith(".jar", StringComparison.OrdinalIgnoreCase))
                payload.TryGetValue(zbJar, out zbArchive);
            if (zbArchive != null)
            {
                mod.ZombieBuddyArchive = zbArchive;
                mod.ZombieBuddyPackage = zbPackage;
                // An explicit FJL manifest owns this archive even when mod.info also names it.
                mod.ZombieBuddyCandidate = !mod.FjlJavaArchives.Contains(zbArchive, PathComparer);
            }
            else if (zbJar.Length > 0)
            {
                mod.ZombieBuddySkipReason = zbPackage.Length == 0 ? "ZombieBuddy requires javaPkgName." :
                    "The ZombieBuddy javaJarFile is absent from the selected Build 42 package.";
            }
            else if (numberedZombieBuddyJar)
            {
                mod.ZombieBuddySkipReason = "Numbered javaJarFile entries require ZombieBuddy 3.x. The embedded adapter reads the unnumbered entry.";
            }
            var startupScripts = payload.Where(file => IsStartupLua(file.Key))
                .OrderBy(file => file.Key, PathComparer)
                .Select(StartupLuaAsset).ToList();
            string registry;
            if (payload.TryGetValue(@"media\registries.lua", out registry))
                startupScripts.Add(new LuaAsset { Path = registry, Phase = -1, Module = "@registries/" + mod.Id });
            mod.LuaSources = startupScripts.ToArray();
            var loaderIds = mod.Requires.Concat(new[] { mod.Id }).ToArray();
            bool zombieBuddy = loaderIds.Any(value => value.Equals("ZombieBuddy", StringComparison.OrdinalIgnoreCase)) ||
                fields.Keys.Any(key => key.StartsWith("javaJarFile", StringComparison.OrdinalIgnoreCase) ||
                    key.StartsWith("javaPkgName", StringComparison.OrdinalIgnoreCase) ||
                    key.StartsWith("ZBVersion", StringComparison.OrdinalIgnoreCase));
            bool fjl = loaderIds.Any(value => value.StartsWith("FadedJavaLoader", StringComparison.OrdinalIgnoreCase) ||
                value.Equals("FJL", StringComparison.OrdinalIgnoreCase)) ||
                mod.FjlJavaArchives.Length > 0;
            mod.JavaLoaders = new[] { zombieBuddy ? "ZombieBuddy" : null, fjl ? "FJL" : null }
                .Where(value => value != null).ToArray();

            if (!WithinBounds(mod, target))
            {
                mod.Status = "Wrong stock build";
                mod.Detail = "Stock " + target + " is outside the mod.info range" +
                    (mod.VersionMin.Length == 0 ? "" : " (versionMin=" + mod.VersionMin + ")") +
                    (mod.VersionMax.Length == 0 ? "" : " (versionMax=" + mod.VersionMax + ")") + ".";
                return mod;
            }
            if (IsJavaProviderId(mod.Id))
            {
                bool buddy = mod.Id.Equals("ZombieBuddy", StringComparison.OrdinalIgnoreCase);
                mod.Status = buddy ? "Built-in compatibility API" : "Built-in loader";
                mod.Detail = buddy
                    ? "FJL provides the ZombieBuddy compatibility API for eligible Java mods. The Workshop agent stays disabled. Individual patches can still fail."
                    : "The bridge starts its embedded FJL loader for selected Java mods. The Workshop copy stays disabled.";
                return mod;
            }
            if (mod.JavaLoaders.Length > 0 || mod.JavaArchives.Length > 0 ||
                payload.Keys.Any(path => path.EndsWith(".class", StringComparison.OrdinalIgnoreCase)))
            {
                if (!IsJavaProviderId(mod.Id) && (mod.ZombieBuddyCandidate || mod.FjlJavaArchives.Length > 0))
                {
                    mod.Status = "Legacy Java candidate";
                    mod.Detail = "The runtime checks the original Java entry points and patch targets at launch.";
                    if (mod.ZombieBuddySkipReason != null)
                        mod.Detail += " " + mod.ZombieBuddySkipReason;
                    if (mod.JavaArchives.Except(mod.BridgeJavaArchives, PathComparer).Except(mod.FjlJavaArchives, PathComparer)
                        .Any(jar => !PathComparer.Equals(jar, mod.ZombieBuddyArchive)))
                        mod.Detail += " Extra JARs without a supported entry point are skipped.";
                }
                else if (!IsJavaProviderId(mod.Id) && mod.ZombieBuddySkipReason != null && mod.LuaSources.Length > 0)
                {
                    mod.Status = "Lua with Java unavailable";
                    mod.Detail = mod.ZombieBuddySkipReason;
                }
                else if (mod.JavaLoaders.Length == 0 && mod.BridgeJavaArchives.Length > 0 &&
                    mod.BridgeJavaArchives.Length == mod.JavaArchives.Length)
                {
                    mod.Status = "PZ: RE Java plugin";
                    mod.Detail = "This JAR declares an entry point for the PZ: RE Workshop runtime.";
                }
                else if (!IsJavaProviderId(mod.Id) && mod.JavaLoaders.Length == 0 && mod.BridgeJavaArchives.Length == 0 &&
                    mod.LuaSources.Length > 0)
                {
                    // Build 42 loads no mod JAR on its own. One with no FJL, ZombieBuddy or bridge entry point
                    // (a -javaagent patch the player installs by hand) is inert in the stock game too.
                    mod.Status = "Lua with Java unavailable";
                    mod.Detail = "The stock game does not load this mod's JAR without a separate Java patch. " +
                        "Its Lua runs without it, as in a stock game where that patch is not installed.";
                }
                else
                {
                    mod.Status = mod.JavaLoaders.Length == 0 ? "Needs JVM" : "Needs " + string.Join(" / ", mod.JavaLoaders);
                    mod.Detail = mod.ZombieBuddySkipReason ?? "The JAR needs game classes or a Java loader API beyond this runtime.";
                }
                return mod;
            }

            if (mod.LuaSources.Length == 0 && mod.CraftingSources.Length == 0 && mod.ItemSources.Length == 0 &&
                mod.SoundSources.Length == 0 && mod.TileSources.Length == 0 &&
                mod.AnimationSources.Length == 0 &&
                !mod.WardrobeSources.Any(file => WardrobeBake.IsVisualInput(file.Key)) &&
                !mod.VehicleSources.Any(file => VehicleBake.IsVehicleMedia(file.Key)) &&
                // A map with no Lua, tiles or scripts of its own is still baked by MapBake.
                !payload.Keys.Any(file => file.StartsWith(@"media\maps\", StringComparison.OrdinalIgnoreCase) &&
                    file.EndsWith(".lotheader", StringComparison.OrdinalIgnoreCase)))
            {
                if (payload.ContainsKey(@"media\sandbox-options.txt"))
                {
                    mod.Status = "Sandbox options";
                    mod.Detail = "Loads the declared sandbox defaults on ef4deb575.";
                    return mod;
                }
                mod.Status = payload.Count == 0 ? "Metadata only" : "Needs native data port";
                mod.Detail = payload.Count == 0 ? "No gameplay payload in the selected layout."
                    : "Files are present, but none are scripts the runtime starts.";
                return mod;
            }
            mod.Status = mod.LuaSources.Length == 0 ? "Metadata only" : "Lua startup candidate";
            mod.Detail = mod.LuaSources.Length + " startup script(s).";
            return mod;
        }

        private static bool IsLua(string path)
        {
            return path.EndsWith(".lua", StringComparison.OrdinalIgnoreCase);
        }

        private static bool IsStartupLua(string path)
        {
            return IsLua(path) && !path.StartsWith(@"media\lua\shared\Translate\", StringComparison.OrdinalIgnoreCase) &&
                StartupLuaRoots.Any(root => path.StartsWith(root, StringComparison.OrdinalIgnoreCase));
        }

        private static LuaAsset StartupLuaAsset(KeyValuePair<string, string> file)
        {
            int phase = Array.FindIndex(StartupLuaRoots, root => file.Key.StartsWith(root, StringComparison.OrdinalIgnoreCase));
            int start = StartupLuaRoots[phase].Length;
            return new LuaAsset {
                Path = file.Value, Phase = phase,
                Module = file.Key.Substring(start, file.Key.Length - start - ".lua".Length).Replace('\\', '/')
            };
        }

        private static int SourceRank(WorkshopMod mod)
        {
            if (mod.WorkshopDraft)
                return 0;
            if (mod.Folder.IndexOf(@"\PZ User Data\", StringComparison.OrdinalIgnoreCase) >= 0)
                return 3;
            return mod.WorkshopId == null ? 2 : 1;
        }

        private static bool IsWorkshopDraft(string folder)
        {
            var mods = Directory.GetParent(folder);
            var contents = mods == null ? null : mods.Parent;
            return contents != null && PathComparer.Equals(mods.Name, "mods") && PathComparer.Equals(contents.Name, "Contents");
        }

        private static string ReadText(string path)
        {
            if (new FileInfo(path).Length > 2 * 1024 * 1024)
                throw new InvalidDataException("Text file exceeds 2 MB: " + path);
            return File.ReadAllText(path);
        }

        private static bool HasFjlManifest(string jar)
        {
            try
            {
                using (var zip = ZipFile.OpenRead(jar))
                    return zip.GetEntry("META-INF/faded-java-mod.json") != null;
            }
            catch (InvalidDataException)
            {
                return false;
            }
        }

        internal static bool IsBridgeJar(string jar)
        {
            try
            {
                using (var zip = ZipFile.OpenRead(jar))
                {
                    var entry = zip.GetEntry("META-INF/MANIFEST.MF");
                    if (entry == null || entry.Length > 1024 * 1024)
                        return false;
                    using (var reader = new StreamReader(entry.Open()))
                    {
                        string line;
                        while (!string.IsNullOrEmpty(line = reader.ReadLine()))
                            if (line.StartsWith("Pzre-Entrypoint: ", StringComparison.OrdinalIgnoreCase))
                                return true;
                    }
                }
                return false;
            }
            catch (InvalidDataException) { return false; }
        }

        private static void ReadPayload(string root, Dictionary<string, string> payload)
        {
            if (!Directory.Exists(root))
                return;
            ReadDirectory(root, "media", payload, true);
            ReadDirectory(root, "java", payload, true);
            ReadRootBinaries(root, payload, true);
        }

        private static void ReadRootBinaries(string root, Dictionary<string, string> payload, bool replace)
        {
            foreach (string path in Directory.GetFiles(root))
            {
                string extension = Path.GetExtension(path);
                if (!PathComparer.Equals(extension, ".jar") && !PathComparer.Equals(extension, ".class") &&
                    !PathComparer.Equals(extension, ".dll"))
                    continue;
                if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                    throw new InvalidDataException("Linked mod payload file: " + path);
                string key = Path.GetFileName(path);
                if (replace || !payload.ContainsKey(key))
                    payload[key] = path;
            }
        }

        private static void ReadDirectory(string root, string relative, Dictionary<string, string> payload, bool replace)
        {
            string folder = Path.Combine(root, relative);
            if (!Directory.Exists(folder))
                return;
            if ((File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException("Linked mod payload directory: " + folder);
            foreach (string path in Directory.GetFiles(folder))
            {
                if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                    throw new InvalidDataException("Linked mod payload file: " + path);
                string key = Path.Combine(relative, Path.GetFileName(path));
                if (replace || !payload.ContainsKey(key))
                    payload[key] = path;
            }
            foreach (string child in Directory.GetDirectories(folder))
                ReadDirectory(root, Path.Combine(relative, Path.GetFileName(child)), payload, replace);
        }

        private static Dictionary<string, string> ReadManifest(string path)
        {
            var fields = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (string line in ReadText(path).Split('\n'))
            {
                int separator = line.IndexOf('=');
                if (separator < 1)
                    continue;
                string key = line.Substring(0, separator).Trim();
                string value = line.Substring(separator + 1).Trim();
                string previous;
                if ((key.Equals("loadModBefore", StringComparison.OrdinalIgnoreCase) ||
                     key.Equals("loadModAfter", StringComparison.OrdinalIgnoreCase) ||
                     key.Equals("require", StringComparison.OrdinalIgnoreCase)) && fields.TryGetValue(key, out previous))
                    value = previous + "," + value;
                fields[key] = value;
            }
            return fields;
        }

        private static string Field(Dictionary<string, string> fields, string key)
        {
            string value;
            return fields.TryGetValue(key, out value) ? value : "";
        }

        private static string[] ModIds(Dictionary<string, string> fields, string key)
        {
            return Field(fields, key).Split(',', ';').Select(value => value.Trim().TrimStart('\\').Trim())
                .Where(value => value.Length > 0).Distinct(StringComparer.Ordinal).ToArray();
        }

        private static Version ParseBuild(string value, int defaultPatch = 0)
        {
            Match match = VersionPattern.Match(value);
            int major;
            int minor = 0;
            int patch = defaultPatch;
            if (!match.Success || !int.TryParse(match.Groups[1].Value, out major) ||
                (match.Groups[2].Success && (!int.TryParse(match.Groups[2].Value, out minor) || minor > 999)) ||
                (match.Groups[3].Success && (!int.TryParse(match.Groups[3].Value, out patch) || patch > 999)))
                return null;
            return new Version(major, minor, patch);
        }

        private static bool WithinBounds(WorkshopMod mod, Version target)
        {
            var min = ParseBuild(mod.VersionMin);
            var max = ParseBuild(mod.VersionMax, 999);
            return (mod.VersionMin.Length == 0 || (min != null && target >= min)) &&
                (mod.VersionMax.Length == 0 || (max != null && target <= max));
        }

        internal List<WorkshopMod> Resolve(IEnumerable<string> ids, Func<WorkshopMod, bool> compatible = null,
            bool embeddedJavaProviders = false)
        {
            compatible = compatible ?? (mod => mod.Supported);
            var byId = Mods.ToLookup(mod => mod.Id, StringComparer.Ordinal);
            var resolved = new List<WorkshopMod>();
            var active = new HashSet<string>(StringComparer.Ordinal);
            var complete = new HashSet<string>(StringComparer.Ordinal);
            foreach (string id in ids)
                Visit(id, byId, active, complete, resolved, "Selection", compatible, embeddedJavaProviders);
            return resolved;
        }

        internal static bool IsEmbedded(WorkshopMod mod, string dependency)
        {
            return mod.Status == "Legacy Java candidate" && (IsJavaProviderId(dependency) ||
                (mod.FjlJavaArchives.Length > 0 && dependency.Equals("FadedJavaLoaderBridge", StringComparison.OrdinalIgnoreCase)));
        }

        private static void Visit(string id, ILookup<string, WorkshopMod> mods, HashSet<string> active,
            HashSet<string> complete, List<WorkshopMod> resolved, string requiredBy, Func<WorkshopMod, bool> compatible,
            bool embeddedJavaProviders)
        {
            if (complete.Contains(id))
                return;
            if (!active.Add(id))
                throw new InvalidOperationException("Dependency cycle at " + id + ".");
            var candidates = mods[id].ToArray();
            if (candidates.Length != 1)
                throw new InvalidOperationException(requiredBy + " requires " + id +
                    (candidates.Length == 0 ? ", which is missing." : ", which has multiple installed copies."));
            var mod = candidates[0];
            if (!compatible(mod))
                throw new InvalidOperationException(mod.Name + " — " + mod.Status + ". " + mod.Detail);
            foreach (string dependency in mod.Requires)
            {
                if (embeddedJavaProviders && IsEmbedded(mod, dependency))
                    continue;
                Visit(dependency, mods, active, complete, resolved, mod.Name, compatible, embeddedJavaProviders);
            }
            active.Remove(id);
            complete.Add(id);
            resolved.Add(mod);
        }
    }
}
