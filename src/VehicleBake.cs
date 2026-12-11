using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

namespace PzreWorkshopBridge
{
    internal static class VehicleBake
    {
        private const string VehicleTable = @"vehicles\vehicles.txt";
        private const string ModelPack = @"vehicles\models.vmdl.cbor";
        private const string TextureRoot = @"textures\vehicles\";
        private const string FullBundle = @"scripts\generated\vehicles";
        private const string RpmScript = @"scripts\generated\sounds\vehicles\vehicle_engine_rpm.txt";
        private const string Labels = @"lua\shared\Translate\EN\IG_UI.json";
        private const string VehicleNameKey = "IGUI_VehicleName";
        private const string VehiclePartKey = "IGUI_VehiclePart";
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly Encoding Utf8 = new UTF8Encoding(false);
        private static readonly Regex ScriptToken = new Regex(
            @"/\*[\s\S]*?\*/|//[^\r\n]*|""(?:\\.|[^""\\\r\n])*""|[{}]|[^\s{}]+",
            RegexOptions.CultureInvariant);
        private static readonly Regex Id = new Regex(@"^[A-Za-z0-9_][A-Za-z0-9_.-]*$", RegexOptions.CultureInvariant);
        private static readonly Regex Reference = new Regex(
            @"(?<skip>/\*[\s\S]*?\*/|//[^\r\n]*|""(?:\\.|[^""\\\r\n])*"")|" +
            @"(?<![\w.])(?<field>file|template!?|engineRPMType)\s*=\s*(?:""(?<id>[A-Za-z0-9_.-]+)""|(?<id>[A-Za-z0-9_.-]+))(?=[\s,/}])",
            RegexOptions.CultureInvariant | RegexOptions.IgnoreCase);
        private static readonly Regex Asset = new Regex(
            @"(?<skip>/\*[\s\S]*?\*/|//[^\r\n]*|""(?:\\.|[^""\\\r\n])*"")|" +
            @"(?<![\w.])(?<field>mesh|texture\w*|invertX)\s*=\s*(?<path>[^,}\r\n]+)",
            RegexOptions.CultureInvariant | RegexOptions.IgnoreCase);

        private static readonly string[] StockScaffolding = {
            "vehicleShadow.png", "fileGuidTable.xml",
            @"tile_definitions\tiledefinitions_noiseworks.patch.tiles.txt",
            @"lua\shared\VehicleZoneDefinition.lua",
            @"lua\shared\Definitions\SmashedCarDefinitions.lua",
            @"lua\server\RandomizedWorldContent\StoryClutter\StoryClutter_Definitions.lua",
            @"lua\server\Vehicles\ProfessionVehicles.lua"
        };

        private enum Kind { Vehicle, Template, Model, Rpm }

        private sealed class Declaration
        {
            internal Kind Type;
            internal string Module;
            internal string Name;
            internal string Body;
            internal bool Workshop;
            internal string StockName {
                get { return Module + "." + Name; }
            }
            internal string NativeName {
                get { return Paths.Equals(Module, "Base") ? Name : StockName; }
            }
            internal string Key {
                get { return Type.ToString() + "\n" + StockName; }
            }
        }

        private sealed class DirectXInput
        {
            internal string Relative;
            internal string Name;
            internal bool InvertX;
        }

        internal static bool IsInput(string path)
        {
            path = path.Replace('/', '\\');
            if (!path.StartsWith(@"media\", StringComparison.OrdinalIgnoreCase))
                return false;
            string relative = path.Substring(@"media\".Length);
            return Script(relative) || Mesh(relative) || Texture(relative) || Paths.Equals(relative, Labels);
        }

        internal static bool IsVehicleMedia(string path)
        {
            path = path.Replace('/', '\\');
            return path.StartsWith(@"media\", StringComparison.OrdinalIgnoreCase) &&
                VehicleVisual(path.Substring(@"media\".Length));
        }

        internal static string[] Prepare(string fork, string runtime, Catalog catalog,
            IEnumerable<WorkshopMod> mods, out string message)
        {
            message = null;
            string stage = null;
            string log = null;
            try
            {
                var selected = new Dictionary<string, string>(Paths);
                var labels = new List<string>();
                foreach (var source in mods.SelectMany(mod => mod.VehicleSources ?? new KeyValuePair<string, string>[0]))
                {
                    string path = source.Key.Replace('/', '\\');
                    if (!IsInput(path))
                        continue;
                    string relative = path.Substring(@"media\".Length);
                    if (Paths.Equals(relative, Labels))
                        labels.Add(source.Value);
                    else
                        selected[relative] = source.Value;
                }
                var additions = selected.Where(file => Script(file.Key)).OrderBy(file => file.Key, Paths)
                    .SelectMany(file => ReadDeclarations(File.ReadAllText(file.Value), true)).ToArray();
                bool visualAssets = selected.Keys.Any(VehicleVisual);
                if (!visualAssets && !additions.Any(script => script.Type != Kind.Model))
                    return new string[0];

                string stock = catalog.StockFolders().Select(folder => Path.Combine(folder, "media"))
                    .FirstOrDefault(folder => Directory.Exists(Path.Combine(folder, FullBundle)));
                string baker = Path.Combine(fork, "pzrbak.exe");
                string originalTable = Path.Combine(fork, "data", VehicleTable);
                string originalModels = Path.Combine(fork, "data", ModelPack);
                if (stock == null || !File.Exists(baker) || !File.Exists(originalTable) || !File.Exists(originalModels))
                {
                    message = "Vehicle conversion needs Build 42 stock media, the fork vehicle registry, and pzrbak.exe.";
                    return new string[0];
                }
                var original = NativeNames(originalTable);
                var definitions = CollectDeclarations(stock, selected, additions);
                var declared = new HashSet<string>(definitions.Where(entry => entry.Workshop && entry.Type == Kind.Vehicle)
                    .Select(entry => entry.NativeName), Paths);
                var declaredRpm = new HashSet<string>(definitions.Where(entry => entry.Workshop && entry.Type == Kind.Rpm)
                    .Select(entry => entry.NativeName), Paths);
                var directX = new Dictionary<string, DirectXInput>(Paths);
                var stagedScripts = WriteDeclarations(definitions, selected, directX);
                stagedScripts.Add(Labels, WriteLabels(Path.Combine(stock, Labels), labels, definitions));
                var inputs = SelectMedia(stock, selected, definitions, directX.Values);
                string cacheName = Fingerprint(baker, originalTable, originalModels, inputs, stagedScripts);
                string cache = Path.Combine(runtime, "baked", cacheName);
                if (BakeCache.Complete(cache, VehicleTable, ModelPack))
                    return Result(fork, cache, cacheName, declared, declaredRpm, original, true, out message);

                string nonce = Guid.NewGuid().ToString("N");
                string shortRoot = Path.Combine(fork, "workshop-bridge");
                string temp = Path.GetTempPath();
                stage = Path.Combine(shortRoot.Length < temp.Length ? shortRoot : temp, ".pvv-" + nonce);
                string media = Path.Combine(stage, "media");
                string output = Path.Combine(stage, "output");
                string logs = Path.Combine(runtime, "baked");
                Directory.CreateDirectory(logs);
                log = Path.Combine(logs, "vehicles-" + nonce.Substring(0, 8) + ".log");
                Directory.CreateDirectory(media);
                var stagedAssets = inputs.ToDictionary(file => file.Key, file => Path.Combine(
                    DirectX(file.Key) ? Path.Combine(stage, "directx") : media, file.Key), Paths);
                foreach (var input in inputs)
                    CraftingBake.Copy(input.Value, stagedAssets[input.Key]);
                foreach (var script in stagedScripts)
                {
                    string target = Path.Combine(media, script.Key);
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    File.WriteAllText(target, script.Value, Utf8);
                }
                if (cacheName != Fingerprint(baker, originalTable, originalModels, stagedAssets, stagedScripts))
                    throw new IOException("A vehicle input changed during staging.");
                foreach (var mesh in directX.Values.OrderBy(input => input.Name, Paths))
                {
                    string target = Path.Combine(media, "models", mesh.Name + ".txt");
                    if (!VehicleDirectX.Convert(stagedAssets[mesh.Relative], target, mesh.Name, mesh.InvertX))
                        File.AppendAllText(log, "Unsupported DirectX vehicle surface " + mesh.Relative + Environment.NewLine, Utf8);
                }
                CraftingBake.Bake(baker, fork, media, output, log, "-domain:vehicles", 420000);
                var rows = Result(fork, output, cacheName, declared, declaredRpm, original, false, out message);
                BakeCache.Publish(output, cache, OutputFiles(output).ToArray());
                return rows;
            }
            catch (IOException error)
            {
                message = Failure(error, log);
                return new string[0];
            }
            catch (UnauthorizedAccessException error)
            {
                message = Failure(error, log);
                return new string[0];
            }
            catch (InvalidDataException error)
            {
                message = Failure(error, log);
                return new string[0];
            }
            catch (Win32Exception error)
            {
                message = Failure(error, log);
                return new string[0];
            }
            catch (TimeoutException error)
            {
                message = Failure(error, log);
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

        private static string Failure(Exception error, string log)
        {
            return "Vehicle conversion failed. " + error.Message + (log == null ? "" : " Bake log " + log);
        }

        private static bool Script(string path)
        {
            return path.StartsWith(@"scripts\", StringComparison.OrdinalIgnoreCase) &&
                path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase);
        }

        private static bool Mesh(string path)
        {
            return (path.StartsWith(@"models_X\", StringComparison.OrdinalIgnoreCase) ||
                path.StartsWith(@"models\", StringComparison.OrdinalIgnoreCase)) &&
                (path.EndsWith(".fbx", StringComparison.OrdinalIgnoreCase) ||
                    path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase) || DirectX(path));
        }

        private static bool DirectX(string path)
        {
            return path.EndsWith(".x", StringComparison.OrdinalIgnoreCase);
        }

        private static bool Texture(string path)
        {
            return path.StartsWith(@"textures\", StringComparison.OrdinalIgnoreCase) &&
                path.EndsWith(".png", StringComparison.OrdinalIgnoreCase);
        }

        private static bool VehicleVisual(string path)
        {
            return (Texture(path) && path.StartsWith(TextureRoot, StringComparison.OrdinalIgnoreCase)) ||
                (Mesh(path) && (path.StartsWith(@"models_X\vehicles\", StringComparison.OrdinalIgnoreCase) ||
                    path.StartsWith(@"models\vehicles\", StringComparison.OrdinalIgnoreCase) ||
                    Path.GetFileName(path).StartsWith("Vehicle", StringComparison.OrdinalIgnoreCase)));
        }

        private static IEnumerable<Declaration> ReadDeclarations(string text, bool workshop)
        {
            if (text.IndexOf("module", StringComparison.OrdinalIgnoreCase) < 0)
                yield break;
            var tokens = ScriptToken.Matches(text).Cast<Match>().Where(token =>
                !token.Value.StartsWith("//", StringComparison.Ordinal) &&
                !token.Value.StartsWith("/*", StringComparison.Ordinal)).ToArray();
            for (int cursor = 0; cursor + 2 < tokens.Length; ++cursor)
            {
                if (!Paths.Equals(tokens[cursor].Value, "module") || !Id.IsMatch(tokens[cursor + 1].Value) ||
                    tokens[cursor + 2].Value != "{")
                    continue;
                string module = tokens[cursor + 1].Value;
                int moduleEnd = CloseBrace(tokens, cursor + 2);
                if (moduleEnd < 0)
                    yield break;
                for (int field = cursor + 3; field < moduleEnd; ++field)
                {
                    int start = field;
                    string word = tokens[field].Value;
                    Kind kind;
                    if (Paths.Equals(word, "template") && field + 1 < moduleEnd &&
                        Paths.Equals(tokens[field + 1].Value, "vehicle"))
                    {
                        ++start;
                        kind = Kind.Template;
                    }
                    else if (Paths.Equals(word, "vehicle"))
                        kind = Kind.Vehicle;
                    else if (Paths.Equals(word, "model"))
                        kind = Kind.Model;
                    else if (Paths.Equals(word, "vehicleEngineRPM"))
                        kind = Kind.Rpm;
                    else
                    {
                        if (word == "{")
                            field = CloseBrace(tokens, field);
                        continue;
                    }
                    if (start + 2 >= moduleEnd || tokens[start + 2].Value != "{" || !Id.IsMatch(tokens[start + 1].Value))
                        continue;
                    int close = CloseBrace(tokens, start + 2);
                    if (close < 0 || close >= moduleEnd)
                        break;
                    int body = tokens[start + 2].Index;
                    yield return new Declaration {
                        Type = kind, Name = tokens[start + 1].Value, Module = module,
                        Body = text.Substring(body, tokens[close].Index + 1 - body), Workshop = workshop
                    };
                    field = close;
                }
                cursor = moduleEnd;
            }
        }

        private static int CloseBrace(Match[] tokens, int open)
        {
            int depth = 0;
            for (int cursor = open; cursor < tokens.Length; ++cursor)
            {
                if (tokens[cursor].Value == "{")
                    ++depth;
                else if (tokens[cursor].Value == "}" && --depth == 0)
                    return cursor;
            }
            return -1;
        }

        private static Declaration[] CollectDeclarations(string stock, Dictionary<string, string> selected,
            IEnumerable<Declaration> added)
        {
            var declarations = new Dictionary<string, Declaration>(Paths);
            foreach (string file in Directory.GetFiles(Path.Combine(stock, FullBundle), "*.txt", SearchOption.AllDirectories)
                .OrderBy(path => path, Paths))
            {
                foreach (var declaration in ReadDeclarations(File.ReadAllText(file), false))
                    declarations[declaration.Key] = declaration;
            }
            foreach (string file in Directory.GetFiles(Path.Combine(stock, "scripts"), "model*.txt").OrderBy(path => path, Paths))
            {
                if (selected.ContainsKey(@"scripts\" + Path.GetFileName(file)))
                    continue;
                foreach (var declaration in ReadDeclarations(File.ReadAllText(file), false).Where(entry => entry.Type == Kind.Model))
                    declarations[declaration.Key] = declaration;
            }
            string rpm = Path.Combine(stock, RpmScript);
            if (!File.Exists(rpm))
                throw new InvalidDataException("The stock vehicle engine RPM declarations are missing.");
            foreach (var declaration in ReadDeclarations(File.ReadAllText(rpm), false).Where(entry => entry.Type == Kind.Rpm))
                declarations[declaration.Key] = declaration;
            foreach (var declaration in added)
                declarations[declaration.Key] = declaration;
            return declarations.Values.OrderBy(entry => entry.Module, Paths).ThenBy(entry => entry.Type)
                .ThenBy(entry => entry.Name, Paths).ToArray();
        }

        private static Dictionary<string, string> WriteDeclarations(Declaration[] declarations,
            Dictionary<string, string> selected, Dictionary<string, DirectXInput> directX)
        {
            var models = declarations.Where(entry => entry.Type == Kind.Model)
                .ToDictionary(entry => entry.StockName, entry => entry.NativeName, Paths);
            var templates = declarations.Where(entry => entry.Type == Kind.Template)
                .ToDictionary(entry => entry.StockName, entry => entry.NativeName, Paths);
            var rpm = declarations.Where(entry => entry.Type == Kind.Rpm)
                .ToDictionary(entry => entry.StockName, entry => entry.NativeName, Paths);
            var output = new Dictionary<string, string>(Paths);
            int index = 0;
            foreach (var group in declarations.Where(entry => entry.Type != Kind.Rpm).GroupBy(entry => entry.Module, Paths))
            {
                var rows = group.ToArray();
                for (int start = 0; start < rows.Length; start += 96)
                {
                    var file = new StringBuilder();
                    file.Append("module ").Append(group.Key).Append("\n{\n");
                    foreach (var entry in rows.Skip(start).Take(96))
                    {
                        string keyword = entry.Type == Kind.Vehicle ? "vehicle" :
                            entry.Type == Kind.Template ? "template vehicle" : "model";
                        string body = entry.Type == Kind.Model ? SubstituteDirectX(entry, selected, directX) :
                            RewriteReferences(entry, models, templates, rpm);
                        file.Append(keyword).Append(' ').Append(entry.NativeName).Append('\n');
                        file.Append(body).Append('\n');
                    }
                    file.Append("}\n");
                    string name = "workshop-" + index.ToString("D4", CultureInfo.InvariantCulture) + ".txt";
                    output.Add(Path.Combine(FullBundle, name), file.ToString());
                    ++index;
                }
            }
            var profiles = new StringBuilder();
            foreach (var group in declarations.Where(entry => entry.Type == Kind.Rpm).GroupBy(entry => entry.Module, Paths))
            {
                profiles.Append("module ").Append(group.Key).Append("\n{\n");
                foreach (var entry in group)
                    profiles.Append("vehicleEngineRPM ").Append(entry.NativeName).Append('\n').Append(entry.Body).Append('\n');
                profiles.Append("}\n");
            }
            output.Add(RpmScript, profiles.ToString());
            return output;
        }

        private static string RewriteReferences(Declaration declaration, Dictionary<string, string> models,
            Dictionary<string, string> templates, Dictionary<string, string> rpm)
        {
            return Reference.Replace(declaration.Body, match =>
            {
                if (match.Groups["skip"].Success)
                    return match.Value;
                Group id = match.Groups["id"];
                string field = match.Groups["field"].Value;
                bool model = Paths.Equals(field, "file");
                int next = match.Index + match.Length;
                if (model && next < declaration.Body.Length && declaration.Body[next] == '/')
                    return match.Value;
                var names = model ? models : Paths.Equals(field, "engineRPMType") ? rpm : templates;
                string native;
                if (id.Value.IndexOf('.') >= 0)
                {
                    if (!names.TryGetValue(id.Value, out native))
                        return match.Value;
                }
                else if (!names.TryGetValue(declaration.Module + "." + id.Value, out native) &&
                    !names.TryGetValue("Base." + id.Value, out native))
                    return match.Value;
                int offset = id.Index - match.Index;
                return match.Value.Substring(0, offset) + native + match.Value.Substring(offset + id.Length);
            });
        }

        private static string SubstituteDirectX(Declaration declaration, Dictionary<string, string> selected,
            Dictionary<string, DirectXInput> directX)
        {
            var fields = Asset.Matches(declaration.Body).Cast<Match>().Where(match => !match.Groups["skip"].Success).ToArray();
            Match mesh = fields.LastOrDefault(match => Paths.Equals(match.Groups["field"].Value, "mesh"));
            if (mesh == null)
                return declaration.Body;
            Group path = mesh.Groups["path"];
            string reference = path.Value.Trim().Trim('"').Replace('/', '\\');
            if (reference.Contains("|") || reference.EndsWith(".fbx", StringComparison.OrdinalIgnoreCase) ||
                reference.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
                return declaration.Body;
            string meshName = DirectX(reference) ? reference.Substring(0, reference.Length - 2) : reference;
            string relative = @"models_X\" + meshName + ".x";
            if (!selected.ContainsKey(relative) || (!DirectX(reference) && selected.ContainsKey(@"models_X\" + meshName + ".fbx")))
                return declaration.Body;
            Match flip = fields.LastOrDefault(match => Paths.Equals(match.Groups["field"].Value, "invertX"));
            bool invertX = flip != null && Paths.Equals(flip.Groups["path"].Value.Trim(), "true");
            string key = relative + (invertX ? ":inverted" : "");
            DirectXInput source;
            if (!directX.TryGetValue(key, out source))
            {
                source = new DirectXInput { Relative = relative, InvertX = invertX,
                    Name = "WorkshopVehicleMesh" + directX.Count.ToString("D4", CultureInfo.InvariantCulture) };
                directX.Add(key, source);
            }
            return declaration.Body.Substring(0, path.Index) + source.Name +
                declaration.Body.Substring(path.Index + path.Length);
        }

        private static string WriteLabels(string stock, IEnumerable<string> selected, IEnumerable<Declaration> definitions)
        {
            var json = new JavaScriptSerializer { MaxJsonLength = 16 * 1024 * 1024 };
            var rows = new SortedDictionary<string, object>(StringComparer.Ordinal);
            foreach (string source in new[] { stock }.Concat(selected))
            {
                if (!File.Exists(source))
                    continue;
                Dictionary<string, object> entries;
                try { entries = json.DeserializeObject(File.ReadAllText(source)) as Dictionary<string, object>; }
                catch (ArgumentException) { continue; }
                catch (InvalidOperationException) { continue; }
                if (entries == null)
                    continue;
                foreach (var entry in entries)
                {
                    string value = entry.Value as string;
                    if (string.IsNullOrWhiteSpace(value) || value.IndexOfAny(new[] { '\n', '\r', '\0' }) >= 0)
                        continue;
                    if (entry.Key.StartsWith(VehicleNameKey, StringComparison.Ordinal) ||
                        entry.Key.StartsWith(VehiclePartKey, StringComparison.Ordinal))
                        rows[entry.Key] = value;
                }
            }
            foreach (var group in definitions.Where(entry => entry.Type == Kind.Vehicle).GroupBy(entry => entry.Name, Paths))
            {
                if (group.Count() != 1)
                    continue;
                var entry = group.First();
                string qualified = VehicleNameKey + entry.NativeName;
                object translation;
                if (!rows.ContainsKey(qualified) && rows.TryGetValue(VehicleNameKey + entry.Name, out translation))
                    rows[qualified] = translation;
            }
            return json.Serialize(rows);
        }

        private static Dictionary<string, string> SelectMedia(string stock, Dictionary<string, string> selected,
            IEnumerable<Declaration> definitions, IEnumerable<DirectXInput> directX)
        {
            var meshes = new HashSet<string>(Paths);
            var textures = new HashSet<string>(Paths);
            foreach (var definition in definitions)
            {
                foreach (Match match in Asset.Matches(definition.Body))
                {
                    if (match.Groups["skip"].Success)
                        continue;
                    string path = match.Groups["path"].Value.Trim().Trim('"').Replace('/', '\\');
                    int separator = path.IndexOf('|');
                    if (separator >= 0)
                        path = path.Substring(0, separator);
                    string stem = AssetStem(path);
                    if (stem.Length == 0)
                        continue;
                    string field = match.Groups["field"].Value;
                    if (Paths.Equals(field, "mesh"))
                        meshes.Add(stem);
                    else if (field.StartsWith("texture", StringComparison.OrdinalIgnoreCase))
                        textures.Add(stem);
                }
            }
            var inputs = new Dictionary<string, string>(Paths);
            foreach (string relative in StockScaffolding)
            {
                string path = Path.Combine(stock, relative);
                if (File.Exists(path))
                    inputs[relative] = path;
            }
            foreach (string directory in new[] { "models", "models_X", "textures" })
            {
                string root = Path.Combine(stock, directory);
                if (!Directory.Exists(root))
                    continue;
                foreach (string file in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories))
                {
                    string relative = file.Substring(stock.Length + 1);
                    if (Needed(relative, meshes, textures))
                        inputs[relative] = file;
                }
            }
            foreach (var file in selected)
                if (Needed(file.Key, meshes, textures))
                    inputs[file.Key] = file.Value;
            foreach (var file in directX)
                inputs[file.Relative] = selected[file.Relative];
            return inputs;
        }

        private static string AssetStem(string path)
        {
            string name = path.Substring(path.LastIndexOf('\\') + 1);
            if (!Id.IsMatch(name))
                return "";
            string extension = Path.GetExtension(name);
            if (Paths.Equals(extension, ".png") || Paths.Equals(extension, ".fbx") || Paths.Equals(extension, ".txt"))
                return Path.GetFileNameWithoutExtension(name);
            return name;
        }

        private static bool Needed(string file, HashSet<string> meshes, HashSet<string> textures)
        {
            if (Mesh(file))
                return !DirectX(file) && (VehicleVisual(file) || meshes.Contains(Path.GetFileNameWithoutExtension(file)));
            return Texture(file) && (VehicleVisual(file) || textures.Contains(Path.GetFileNameWithoutExtension(file)));
        }

        private static string Fingerprint(string baker, string originalTable, string originalModels,
            Dictionary<string, string> inputs, Dictionary<string, string> scripts)
        {
            using (var sha = SHA256.Create())
            using (var hashing = new CryptoStream(Stream.Null, sha, CryptoStreamMode.Write))
            using (var writer = new BinaryWriter(hashing, Utf8, true))
            {
                writer.Write("PZRE-vehicle-assets-4");
                foreach (string path in new[] { baker, originalTable, originalModels })
                    HashFile(writer, path);
                foreach (var input in inputs.OrderBy(entry => entry.Key, Paths))
                {
                    writer.Write(input.Key);
                    HashFile(writer, input.Value);
                }
                foreach (var script in scripts.OrderBy(entry => entry.Key, Paths))
                {
                    writer.Write(script.Key);
                    writer.Write(script.Value);
                }
                writer.Flush();
                hashing.FlushFinalBlock();
                return "vehicles-" + BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant();
            }
        }

        private static void HashFile(BinaryWriter hash, string path)
        {
            using (var file = File.OpenRead(path))
            {
                hash.Write(file.Length);
                file.CopyTo(hash.BaseStream);
            }
        }

        private static HashSet<string> NativeNames(string path)
        {
            return new HashSet<string>(File.ReadLines(path).Where(line => line.StartsWith("vehicle ", StringComparison.Ordinal))
                .Select(line => line.Substring("vehicle ".Length).Trim()).Where(name => name.Length != 0), Paths);
        }

        private static uint NativeMeshCount(string path)
        {
            using (var input = new BinaryReader(File.OpenRead(path)))
            {
                // ef4 writes a version-2 PZDF header, then the mesh payload prefixed by its little-endian record count.
                if (input.ReadUInt32() != 0xa5f7d9d9u)
                    throw new InvalidDataException("The vehicle bake produced an unsupported mesh package.");
                ExpectText(input, "pzd");
                ExpectText(input, "PZDF");
                ExpectText(input, "kind");
                ExpectText(input, "VMDL");
                ExpectText(input, "stamp");
                if (ReadCborCount(input, 2) != 8)
                    throw new InvalidDataException("The vehicle mesh package has an invalid stamp.");
                input.ReadUInt64();
                ExpectText(input, "version");
                if (ReadCborCount(input, 0) != 2)
                    throw new InvalidDataException("The vehicle mesh package version is unsupported.");
                ExpectText(input, "sections");
                if (ReadCborCount(input, 4) != 1 || ReadCborCount(input, 5) != 2)
                    throw new InvalidDataException("The vehicle mesh package section table is unsupported.");
                ExpectText(input, "len");
                uint length = ReadCborCount(input, 0);
                ExpectText(input, "name");
                ExpectText(input, "meshes");
                if (ReadCborCount(input, 2) != length || length < 4 || length != input.BaseStream.Length - input.BaseStream.Position)
                    throw new InvalidDataException("The vehicle mesh payload is incomplete.");
                uint count = input.ReadUInt32();
                if (count == 0 || count > (length - 4) / 2)
                    throw new InvalidDataException("The vehicle mesh list has an invalid record count.");
                return count;
            }
        }

        private static void ExpectText(BinaryReader input, string expected)
        {
            if (ReadCborCount(input, 3) != expected.Length || Encoding.ASCII.GetString(input.ReadBytes(expected.Length)) != expected)
                throw new InvalidDataException("The vehicle mesh package is missing its " + expected + " field.");
        }

        private static uint ReadCborCount(BinaryReader input, int kind)
        {
            int marker = input.ReadByte();
            int extra = marker & 31;
            if ((marker >> 5) != kind || extra > 26)
                throw new InvalidDataException("The vehicle mesh package has an unsupported CBOR field.");
            if (extra < 24)
                return (uint)extra;
            uint size = 0;
            for (int i = 0; i < (1 << (extra - 24)); ++i)
                size = (size << 8) | input.ReadByte();
            return size;
        }

        private static IEnumerable<string> OutputFiles(string output)
        {
            foreach (string relative in new[] { VehicleTable, ModelPack, @"vehicles\names.txt", @"vehicles\part_names.txt",
                @"vehicles\engine_rpm.txt" })
                if (File.Exists(Path.Combine(output, relative)))
                    yield return relative;
            string textures = Path.Combine(output, TextureRoot);
            if (Directory.Exists(textures))
                foreach (string path in Directory.GetFiles(textures, "*.png", SearchOption.AllDirectories).OrderBy(file => file, Paths))
                    yield return path.Substring(output.Length + 1);
        }

        private static string[] Result(string fork, string output, string key, HashSet<string> declared,
            HashSet<string> declaredRpm, HashSet<string> original, bool cached, out string message)
        {
            string registry = Path.Combine(output, VehicleTable);
            string archive = Path.Combine(output, ModelPack);
            if (!File.Exists(registry) || !File.Exists(archive))
                throw new InvalidDataException("The vehicle bake did not produce its registry and model pack together.");
            uint meshes = NativeMeshCount(archive);
            var produced = NativeNames(registry);
            var missingStock = original.Except(produced, Paths).Take(6).ToArray();
            if (missingStock.Length != 0)
                throw new InvalidDataException("The staged vehicle data omitted stock vehicles " + string.Join(", ", missingStock) + ".");
            string vehicle = "";
            foreach (string line in File.ReadLines(registry))
            {
                if (line.StartsWith("vehicle ", StringComparison.Ordinal))
                    vehicle = line.Substring("vehicle ".Length).Trim();
                if (line.StartsWith("model ", StringComparison.Ordinal))
                {
                    int split = line.IndexOf(' ', "model ".Length);
                    uint model;
                    if (split <= "model ".Length || !uint.TryParse(line.Substring("model ".Length,
                        split - "model ".Length), NumberStyles.None, CultureInfo.InvariantCulture, out model) || model >= meshes)
                        throw new InvalidDataException("The vehicle bake assigned an unavailable mesh to " + vehicle + ".");
                }
                if (!line.StartsWith("skin ", StringComparison.Ordinal) && !line.StartsWith("tex ", StringComparison.Ordinal))
                    continue;
                string name = line.Substring(line.LastIndexOf(' ') + 1).Trim();
                if (!Id.IsMatch(name))
                    continue;
                string relative = TextureRoot + name + ".png";
                if (!File.Exists(Path.Combine(output, relative)) && !File.Exists(Path.Combine(fork, "data", relative)))
                    throw new InvalidDataException("The vehicle bake referenced a missing texture " + name + ".");
            }
            string[] files = OutputFiles(output).ToArray();
            var missing = declared.Except(produced, Paths).OrderBy(name => name, Paths).ToArray();
            message = (cached ? "Reused" : "Prepared") + " the native vehicle registry and " +
                files.Count(file => file.EndsWith(".png", StringComparison.OrdinalIgnoreCase)) +
                " textures. Included " + (declared.Count - missing.Length) + " of " + declared.Count +
                " Workshop vehicle declarations.";
            if (missing.Length != 0)
                message += " The native baker omitted " + string.Join(", ", missing.Take(6).ToArray()) +
                    (missing.Length > 6 ? " and " + (missing.Length - 6) + " more." : ".");
            if (declaredRpm.Count != 0)
            {
                string rpm = Path.Combine(output, @"vehicles\engine_rpm.txt");
                var rpmNames = new HashSet<string>(Paths);
                if (File.Exists(rpm))
                    rpmNames.UnionWith(File.ReadLines(rpm).Where(line => line.StartsWith("rpm ", StringComparison.Ordinal))
                        .Select(line => line.Split(' ')[1]));
                message += " Included " + declaredRpm.Count(rpmNames.Contains) + " of " + declaredRpm.Count +
                    " Workshop engine RPM profiles.";
            }
            return files.Select(file => {
                string relative = file.Replace('\\', '/');
                return "asset\tdata/" + relative + "\tworkshop-bridge/runtime/baked/" + key + "/" + relative;
            }).ToArray();
        }
    }
}
