using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    internal static class WorldFluidBake
    {
        private const string CatalogFile = @"town\catalog.twnc.cbor";
        private const string Section = "fluid_objects";
        private static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        private static readonly CultureInfo Culture = CultureInfo.InvariantCulture;
        private static readonly StringComparer Names = StringComparer.OrdinalIgnoreCase;
        private static readonly Regex Tokens = new Regex(
            @"/\*[\s\S]*?\*/|//[^\r\n]*|""(?:\\.|[^""\\])*""|[{}=,;\r\n]|[^\s{}=,;]+",
            RegexOptions.CultureInvariant);

        private sealed class Block
        {
            internal string Header;
            internal readonly List<Block> Children = new List<Block>();
            internal readonly List<KeyValuePair<string, string>> Fields = new List<KeyValuePair<string, string>>();

            internal string Value(string key, string fallback = "")
            {
                return Fields.LastOrDefault(field => Names.Equals(field.Key, key)).Value ?? fallback;
            }

            internal Block Child(string header)
            {
                return Children.LastOrDefault(child => Names.Equals(child.Header, header));
            }
        }

        internal static string[] Prepare(string fork, string runtime, IEnumerable<WorkshopMod> mods, out string message,
            IEnumerable<string> profile = null)
        {
            message = null;
            try
            {
                var sources = mods.SelectMany(mod => mod.ItemSources.OrderBy(file => file.Key, Names))
                    .Where(file => file.Key.StartsWith(@"media\scripts\", StringComparison.OrdinalIgnoreCase) &&
                        file.Key.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
                    .GroupBy(file => file.Key, Names).Select(group => group.Last());
                TownPack catalog = null;
                string input = null;
                Dictionary<string, int> sprites = null;
                var definitions = new Dictionary<int, string>();
                int skipped = 0;
                foreach (var source in sources)
                {
                    string script = File.ReadAllText(ForkInstall.FileSystemPath(source.Value));
                    if (script.IndexOf("FluidContainer", StringComparison.OrdinalIgnoreCase) < 0 ||
                        script.IndexOf("SpriteConfig", StringComparison.OrdinalIgnoreCase) < 0)
                        continue;
                    var document = ReadScript(script);
                    if (document == null)
                    {
                        ++skipped;
                        continue;
                    }
                    if (catalog == null)
                    {
                        input = BakeCache.NativeInput(fork, CatalogFile, profile ?? Enumerable.Empty<string>());
                        catalog = new TownPack(ForkInstall.FileSystemPath(input), "TWNC", 6);
                        var names = Utf8.GetString(catalog.Read("names")).Split(new[] { '\n' }, StringSplitOptions.RemoveEmptyEntries);
                        sprites = names.Select((name, id) => new { name, id }).ToDictionary(entry => entry.name, entry => entry.id);
                    }
                    AddDefinitions(document, sprites, definitions, ref skipped);
                }
                if (definitions.Count == 0)
                {
                    if (skipped != 0)
                        message = "No authored fluid objects matched supported native sprite declarations.";
                    return new string[0];
                }

                string original = Utf8.GetString(catalog.Read(Section));
                var stock = original.Split('\n').Where(line => !Replaces(line, definitions));
                string section = string.Join("\n", stock).TrimEnd('\r', '\n') + "\n" +
                    string.Join("\n", definitions.OrderBy(entry => entry.Key).Select(entry => entry.Value)) + "\n";
                string key;
                using (var hash = SHA256.Create())
                using (var stream = File.OpenRead(ForkInstall.FileSystemPath(input)))
                {
                    string basis = BitConverter.ToString(hash.ComputeHash(stream));
                    key = "world-fluid-" + BitConverter.ToString(hash.ComputeHash(Utf8.GetBytes(basis + "\n" + section)))
                        .Replace("-", "").ToLowerInvariant();
                }
                string baked = Path.Combine(runtime, "baked");
                string cache = Path.Combine(baked, key);
                if (!BakeCache.Complete(cache, CatalogFile))
                {
                    string stage = Path.Combine(baked, ".fluid-" + Guid.NewGuid().ToString("N"));
                    string output = Path.Combine(stage, CatalogFile);
                    try
                    {
                        catalog.Write(ForkInstall.FileSystemPath(output),
                            new Dictionary<string, byte[]> { { Section, Utf8.GetBytes(section) } },
                            new Dictionary<string, List<byte[]>>());
                        BakeCache.Publish(stage, cache, CatalogFile);
                    }
                    finally
                    {
                        File.Delete(ForkInstall.FileSystemPath(output));
                        if (Directory.Exists(ForkInstall.FileSystemPath(Path.GetDirectoryName(output))))
                            Directory.Delete(ForkInstall.FileSystemPath(Path.GetDirectoryName(output)));
                        if (Directory.Exists(ForkInstall.FileSystemPath(stage)))
                            Directory.Delete(ForkInstall.FileSystemPath(stage));
                    }
                }
                message = "Prepared " + definitions.Count + " native Workshop fluid object sprites.";
                if (skipped != 0)
                    message += " Skipped " + skipped + " unsupported fluid object declarations or facings.";
                string relative = CatalogFile.Replace('\\', '/');
                return new[] { "asset\tdata/" + relative + "\tworkshop-bridge/runtime/baked/" + key + "/" + relative };
            }
            catch (Exception error)
            {
                if (!(error is IOException || error is UnauthorizedAccessException || error is ArgumentException))
                    throw;
                message = "Workshop fluid objects could not be prepared. " + error.Message;
                return new string[0];
            }
        }

        private static Block ReadScript(string script)
        {
            var root = new Block();
            var stack = new Stack<Block>();
            stack.Push(root);
            var clause = new List<string>();
            foreach (Match match in Tokens.Matches(script))
            {
                string token = match.Value;
                if (token.StartsWith("//", StringComparison.Ordinal) || token.StartsWith("/*", StringComparison.Ordinal))
                    continue;
                var current = stack.Peek();
                if (token == "{")
                {
                    var child = new Block { Header = string.Join(" ", clause) };
                    current.Children.Add(child);
                    stack.Push(child);
                    clause.Clear();
                }
                else if (token == "}" || token == "," || token == ";" || token == "\r" || token == "\n")
                {
                    if (clause.Count >= 2 && clause[1] == "=")
                    {
                        var value = string.Join(" ", clause.Skip(2)).Trim('"');
                        current.Fields.Add(new KeyValuePair<string, string>(clause[0], value));
                        clause.Clear();
                    }
                    if (token == "}")
                    {
                        if (stack.Count < 2)
                            return null;
                        stack.Pop();
                        clause.Clear();
                    }
                }
                else
                    clause.Add(token);
            }
            return stack.Count == 1 ? root : null;
        }

        private static void AddDefinitions(Block document, Dictionary<string, int> sprites,
            Dictionary<int, string> definitions, ref int skipped)
        {
            foreach (var module in document.Children.Where(block => Starts(block, "module ")))
            foreach (var entity in module.Children.Where(block => Starts(block, "entity ")))
            {
                var fluid = entity.Child("component FluidContainer");
                var config = entity.Child("component SpriteConfig");
                if (fluid == null || config == null)
                    continue;
                float capacity, rain, min, max;
                if (!Number(fluid, "Capacity", out capacity) || capacity <= 0 ||
                    !Number(fluid, "RainFactor", out rain) || !Number(fluid, "InitialPercentMin", out min) ||
                    !Number(fluid, "InitialPercentMax", out max) || min > max || max > 1)
                {
                    ++skipped;
                    continue;
                }
                string moduleName = module.Header.Substring("module ".Length);
                string name = entity.Header.Substring("entity ".Length);
                string id = Names.Equals(moduleName, "Base") ? name : moduleName + "." + name;
                string container = fluid.Value("ContainerName", name).Replace(' ', '_');
                string init = string.Join(",", (fluid.Child("Fluids") ?? new Block()).Fields
                    .Where(field => Names.Equals(field.Key, "fluid")).Select(field => field.Value.Replace(" ", "")));
                if (init.Length == 0)
                    init = "-";
                string locked = Flag(fluid.Value("InputLocked"));
                string clean = Flag(fluid.Value("FillsWithCleanWater"));
                var ui = entity.Child("component UiConfig");
                string display = "-";
                if (ui != null)
                {
                    var skin = module.Child("xuiSkin " + ui.Value("xuiSkin"));
                    var style = skin == null ? null : skin.Child("entity " + ui.Value("entityStyle"));
                    if (style != null)
                        display = style.Value("DisplayName", "-").Replace(' ', '_');
                }
                foreach (var face in config.Children.Where(block => Starts(block, "face ")))
                {
                    string facing = face.Header.Substring("face ".Length).ToUpperInvariant();
                    var rows = face.Children.Where(block => Names.Equals(block.Header, "layer"))
                        .SelectMany(layer => layer.Fields.Where(field => Names.Equals(field.Key, "row"))).ToArray();
                    int sprite;
                    if (facing.Length != 1 || "NESW".IndexOf(facing, StringComparison.Ordinal) < 0 ||
                        rows.Length != 1 || !sprites.TryGetValue(rows[0].Value, out sprite))
                    {
                        ++skipped;
                        continue;
                    }
                    definitions[sprite] = string.Format(Culture, "{0} {1} {2} {3:R} {4:R} {5:R} {6:R} {7} {8} 1 {9} {10} -1 {11}",
                        sprite, id, facing, capacity, rain, min, max, locked, clean, container, init, display);
                }
            }
        }

        private static bool Starts(Block block, string prefix)
        {
            return block.Header.StartsWith(prefix, StringComparison.OrdinalIgnoreCase);
        }

        private static bool Number(Block block, string key, out float number)
        {
            return float.TryParse(block.Value(key, "0"), NumberStyles.Float, Culture, out number) &&
                !float.IsNaN(number) && !float.IsInfinity(number) && number >= 0;
        }

        private static string Flag(string text)
        {
            return Names.Equals(text, "true") || text == "1" ? "1" : "0";
        }

        private static bool Replaces(string line, Dictionary<int, string> definitions)
        {
            var parts = line.Split(new[] { ' ', '\t' }, 2, StringSplitOptions.RemoveEmptyEntries);
            int sprite;
            return parts.Length != 0 && int.TryParse(parts[0], NumberStyles.None, Culture, out sprite) && definitions.ContainsKey(sprite);
        }
    }
}
