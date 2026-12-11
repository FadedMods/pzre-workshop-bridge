using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Xml;

namespace PzreWorkshopBridge
{
    internal static class AnimationBake
    {
        private const string Media = @"media\";
        private const string ClipRoot = "anims_X";
        private const string Graph = @"anim\player.json";
        private const string Actions = @"crafting\actions.txt";
        private const string FileGuids = "fileGuidTable.xml";
        private const string Coverage = "workshop-animation-coverage.txt";
        private static readonly string[] Outputs = {
            Graph, @"anim\clips.pzcl.cbor", @"anim\zombie_clips.pzcl.cbor",
            @"anim\zombie_footsteps.txt", @"anim\zombie_sounds.txt"
        };
        private static readonly string[] GraphRoots = {
            @"actiongroups\player", @"actiongroups\player-vehicle", @"AnimSets\player",
            @"AnimSets\player-vehicle", @"AnimSets\zombie"
        };
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false);
        private static readonly Regex SetHeader = new Regex(
            @"^[ \t]*AnimationSet(?:\s+([A-Za-z0-9_.-]+))?\s*\{", RegexOptions.Multiline | RegexOptions.CultureInvariant);

        internal static bool IsInput(string path)
        {
            if (!path.StartsWith(Media, StringComparison.OrdinalIgnoreCase)) return false;
            string relative = path.Substring(Media.Length);
            return IsGraph(relative) || (Under(relative, ClipRoot) && IsClipExtension(Path.GetExtension(relative)));
        }

        private static bool Under(string path, string folder)
        {
            return path.StartsWith(folder + "\\", StringComparison.OrdinalIgnoreCase);
        }

        private static bool IsGraph(string relative)
        {
            return Paths.Equals(Path.GetExtension(relative), ".xml") && GraphRoots.Any(root => Under(relative, root));
        }

        private static bool IsClipExtension(string extension)
        {
            return Paths.Equals(extension, ".x") || Paths.Equals(extension, ".fbx") ||
                Paths.Equals(extension, ".glb") || Paths.Equals(extension, ".gltf");
        }

        internal static string[] Prepare(string fork, string runtime, Catalog catalog, IEnumerable<WorkshopMod> mods,
            IEnumerable<string> profile, out string message)
        {
            message = null;
            var enabled = mods.ToArray();
            var selected = enabled.SelectMany(mod => mod.AnimationSources.OrderBy(file => file.Key, Paths)).ToArray();
            if (selected.Length == 0) return new string[0];

            string stage = null;
            string tempRoot = null;
            string log = null;
            var deferred = new List<string>();
            try
            {
                string stock = catalog.StockFolders().Select(folder => Path.Combine(folder, "media")).FirstOrDefault(folder =>
                    GraphRoots.All(root => Directory.Exists(Path.Combine(folder, root))) && Directory.Exists(Path.Combine(folder, ClipRoot)));
                string baker = Path.Combine(fork, "pzrbak.exe");
                if (stock == null || !File.Exists(baker))
                    throw new IOException("Animation conversion needs stock Build 42 animation data and pzrbak.exe.");

                var stockFiles = ReadStockGraphs(stock);
                var clips = new Dictionary<string, string>(Paths);
                AddNativeClips(clips, Path.Combine(stock, ClipRoot));
                AddNativeClips(clips, Path.Combine(fork, "pzre", ClipRoot));
                string actions = BakeCache.NativeInput(fork, Actions, profile);
                var guidFiles = new[] { new KeyValuePair<string, string>("game", Path.Combine(stock, FileGuids)) }
                    .Concat(enabled.SelectMany(mod => new[] { "common", mod.ContentVersion }.Distinct(Paths)
                        .Select(layer => new KeyValuePair<string, string>(mod.Id, Path.Combine(mod.Folder, layer, "media", FileGuids)))))
                    .Where(file => File.Exists(file.Value)).ToArray();
                var selectedClips = selected.Where(entry => Under(entry.Key.Substring(Media.Length), ClipRoot)).ToArray();
                var binary = selectedClips.Where(entry => !Paths.Equals(Path.GetExtension(entry.Key), ".x")).ToArray();
                var importer = binary.Length == 0 ? null : BinaryAnimationImport.Find(stock);
                byte[] adapter = importer == null ? null : ForkRuntime.Resource("Pzre.AnimationImport");
                var inputs = selected.Concat(guidFiles);
                if (importer != null) inputs = inputs.Concat(importer.Dependencies(binary));
                string key = Fingerprint(stockFiles, clips, inputs, baker, actions, adapter);
                string baked = Path.Combine(runtime, "baked");
                string cache = Path.Combine(baked, key);
                var cachedFiles = Outputs.Concat(new[] { Coverage }).ToArray();
                if (BakeCache.Complete(cache, cachedFiles))
                {
                    message = Summary(cache, true);
                    return ProfileRows(key);
                }

                Directory.CreateDirectory(baked);
                string nonce = Guid.NewGuid().ToString("N");
                // The launcher uses .NET Framework's path limits and Workshop graph paths can be deep.
                tempRoot = Path.GetFullPath(Path.GetTempPath()).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
                stage = Path.Combine(tempRoot, "pzra-" + Path.GetRandomFileName());
                string media = Path.Combine(stage, "media");
                string stageClips = Path.Combine(media, ClipRoot);
                string output = Path.Combine(stage, "output");
                log = Path.Combine(baked, "animation-" + nonce.Substring(0, 8) + ".log");
                Directory.CreateDirectory(stageClips);
                Directory.CreateDirectory(Path.Combine(stage, "pzre", ClipRoot));

                var workshopClips = new HashSet<string>(Paths);
                var converted = importer == null ? new Dictionary<string, BinaryAnimationImport.Clip[]>(Paths) :
                    importer.Convert(stage, binary, adapter, log, deferred);
                var fileNames = new HashSet<string>(clips.Keys, Paths);
                fileNames.UnionWith(selectedClips.Where(entry => Paths.Equals(Path.GetExtension(entry.Key), ".x") ||
                        converted.ContainsKey(entry.Value))
                    .Select(entry => Path.GetFileNameWithoutExtension(entry.Key)));
                foreach (var file in selectedClips)
                {
                    if (Paths.Equals(Path.GetExtension(file.Key), ".x"))
                    {
                        try { StageTextClips(file, stageClips, fileNames, workshopClips); }
                        catch (InvalidDataException error) { deferred.Add("Clip needs conversion: " + file.Key + " [" + error.Message + "]"); }
                    }
                    else if (importer == null)
                        deferred.Add("Clip needs conversion: " + file.Key + " [The installed Build 42 animation importer is unavailable.]");
                    else
                    {
                        BinaryAnimationImport.Clip[] imported;
                        if (!converted.TryGetValue(file.Value, out imported)) continue;
                        string stem = Path.GetFileNameWithoutExtension(file.Key);
                        foreach (var clip in imported)
                        {
                            if (!Paths.Equals(clip.Name, stem) && fileNames.Contains(clip.Name)) continue;
                            CraftingBake.Copy(clip.File, Path.Combine(stageClips, clip.Name + ".x"));
                            workshopClips.Add(clip.Name);
                        }
                    }
                }

                StageSkateboardAliases(enabled, converted, fileNames, stageClips, workshopClips);
                foreach (var clip in clips)
                    if (!workshopClips.Contains(clip.Key))
                        CraftingBake.Copy(clip.Value, Path.Combine(stageClips, clip.Key + ".x"));
                var available = new HashSet<string>(clips.Keys, Paths);
                available.UnionWith(workshopClips);

                var workshopActions = new HashSet<string>(StringComparer.Ordinal);
                int workshopGraphs = StageGraphs(media, stockFiles, selected, guidFiles, available, workshopActions, deferred);

                if (workshopClips.Count == 0 && workshopGraphs == 0)
                {
                    File.WriteAllLines(log, deferred, Utf8);
                    message = "The selected animations need clip conversion. Details are in " + Path.GetFileName(log) + ".";
                    return new string[0];
                }

                // The animation domain consumes the crafting action table built for this profile.
                StageActionNames(actions, Path.Combine(output, Actions), workshopActions);
                CraftingBake.Bake(baker, stage, media, output, log, "-domain:anim -skip:crafting", 420000);
                int variableCount = ValidateOutput(fork, output);
                string summary = string.Format(CultureInfo.InvariantCulture,
                    "{0} graph files, {1} staged clips, {2} Animator variables, {3} imported binary animation files",
                    workshopGraphs, workshopClips.Count, variableCount, converted.Count);
                File.WriteAllLines(Path.Combine(output, Coverage), new[] { summary, deferred.Count.ToString(CultureInfo.InvariantCulture) }
                    .Concat(deferred), Utf8);
                BakeCache.Publish(output, cache, cachedFiles);
                message = Summary(cache, false);
                return ProfileRows(key);
            }
            catch (Exception problem)
            {
                if (!(problem is IOException || problem is InvalidDataException || problem is UnauthorizedAccessException ||
                    problem is ArgumentException || problem is InvalidOperationException || problem is TimeoutException ||
                    problem is XmlException || problem is System.ComponentModel.Win32Exception))
                    throw;
                if (log != null)
                {
                    try
                    {
                        File.AppendAllText(log, Environment.NewLine + problem + Environment.NewLine, Utf8);
                        File.AppendAllLines(log, deferred, Utf8);
                    }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
                message = "Workshop animation bake unavailable. " + problem.Message +
                    (log == null ? "" : " See " + Path.GetFileName(log) + ".");
                return new string[0];
            }
            finally
            {
                if (stage != null && Paths.Equals(Path.GetDirectoryName(Path.GetFullPath(stage)), tempRoot) &&
                    Path.GetFileName(stage).StartsWith("pzra-", StringComparison.Ordinal) && Directory.Exists(stage))
                {
                    try { Directory.Delete(stage, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        private static void StageSkateboardAliases(WorkshopMod[] mods,
            Dictionary<string, BinaryAnimationImport.Clip[]> converted, HashSet<string> fileNames,
            string stageClips, HashSet<string> workshopClips)
        {
            foreach (var source in mods.Where(mod => Paths.Equals(mod.Id, "OnTheMove")).SelectMany(mod => mod.AnimationSources))
            {
                string name = Path.GetFileNameWithoutExtension(source.Key);
                BinaryAnimationImport.Clip[] imported;
                if (!name.StartsWith("Bob_Skateboard_AimSkateboard", StringComparison.OrdinalIgnoreCase) ||
                    !converted.TryGetValue(source.Value, out imported)) continue;
                var clip = imported.FirstOrDefault(entry => Paths.Equals(entry.Name, name));
                string alias = "Bob_OTM_" + name.Substring("Bob_".Length);
                if (clip == null || fileNames.Contains(alias) || workshopClips.Contains(alias)) continue;

                // OnTheMove's XML uses the OTM prefix for these clips.
                CraftingBake.Copy(clip.File, Path.Combine(stageClips, alias + ".x"));
                workshopClips.Add(alias);
            }
        }

        private static Dictionary<string, string> ReadStockGraphs(string stock)
        {
            var result = new Dictionary<string, string>(Paths);
            foreach (string root in GraphRoots)
                foreach (string path in Directory.EnumerateFiles(Path.Combine(stock, root), "*.xml", SearchOption.AllDirectories))
                    result[path.Substring(stock.Length + 1)] = path;
            return result;
        }

        private static void AddNativeClips(Dictionary<string, string> clips, string root)
        {
            if (!Directory.Exists(root)) return;
            foreach (string path in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories)
                .Where(path => Paths.Equals(Path.GetExtension(path), ".x")).OrderBy(path => path, Paths))
                clips[Path.GetFileNameWithoutExtension(path)] = path;
        }

        private static string Fingerprint(Dictionary<string, string> graphs, Dictionary<string, string> clips,
            IEnumerable<KeyValuePair<string, string>> mods, string baker, string actions, byte[] adapter)
        {
            using (var sha = SHA256.Create())
            using (var values = new MemoryStream())
            using (var writer = new BinaryWriter(values, Utf8, true))
            {
                writer.Write("animation-ef4-v9");
                writer.Write(adapter != null);
                if (adapter != null) writer.Write(sha.ComputeHash(adapter));
                foreach (var file in graphs.OrderBy(entry => entry.Key, Paths)
                    .Concat(clips.OrderBy(entry => entry.Key, Paths))
                    .Concat(mods).Concat(new[] {
                        new KeyValuePair<string, string>("pzrbak.exe", baker), new KeyValuePair<string, string>(Actions, actions)
                    }))
                {
                    writer.Write(file.Key);
                    using (var data = File.OpenRead(file.Value)) writer.Write(sha.ComputeHash(data));
                }
                writer.Flush();
                values.Position = 0;
                return "animation-" + BitConverter.ToString(sha.ComputeHash(values)).Replace("-", "").ToLowerInvariant();
            }
        }

        private static XmlDocument ReadXml(string xml)
        {
            var settings = new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit, XmlResolver = null };
            using (var reader = XmlReader.Create(xml, settings))
            {
                var document = new XmlDocument { XmlResolver = null };
                document.Load(reader);
                return document;
            }
        }

        private sealed class GraphSource
        {
            internal string File;
            internal bool Workshop;
            internal XmlDocument Rewritten;
            internal string[] ActionNames;
        }

        private static int StageGraphs(string media, Dictionary<string, string> stock,
            IEnumerable<KeyValuePair<string, string>> selected, IEnumerable<KeyValuePair<string, string>> guidFiles,
            ISet<string> clips, ISet<string> actions, IList<string> deferred)
        {
            var guids = new Dictionary<string, string>(Paths);
            foreach (var file in guidFiles)
            {
                foreach (XmlElement entry in ReadXml(file.Value).SelectNodes("/fileGuidTable/files"))
                {
                    var guid = entry["guid"];
                    var path = entry["path"];
                    if (guid == null || path == null) continue;
                    string relative = path.InnerText.Trim().Replace('/', '\\');
                    if (relative.StartsWith(Media, StringComparison.OrdinalIgnoreCase) && IsGraph(relative.Substring(Media.Length)))
                        guids[file.Key + "-" + guid.InnerText.Trim()] = relative.Substring(Media.Length);
                }
            }

            var candidates = stock.ToDictionary(file => file.Key,
                file => new List<GraphSource> { new GraphSource { File = file.Value } }, Paths);
            foreach (var file in selected.Where(entry => IsGraph(entry.Key.Substring(Media.Length))))
            {
                string relative = file.Key.Substring(Media.Length);
                List<GraphSource> layers;
                if (!candidates.TryGetValue(relative, out layers))
                    candidates[relative] = layers = new List<GraphSource>();
                layers.Add(new GraphSource { File = file.Value, Workshop = true });
            }

            var graphs = new Dictionary<string, GraphSource>(Paths);
            var visiting = new HashSet<string>(Paths);
            foreach (string relative in candidates.Keys.OrderBy(path => path, Paths))
            {
                var source = ResolveGraph(media, relative, candidates, guids, clips, graphs, visiting, deferred);
                if (source == null) continue;
                if (source.Workshop && source.ActionNames != null) actions.UnionWith(source.ActionNames);
                string destination = Path.Combine(media, relative);
                if (source.Rewritten == null)
                    CraftingBake.Copy(source.File, destination);
                else
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(destination));
                    using (var writer = XmlWriter.Create(destination, new XmlWriterSettings { Encoding = Utf8 }))
                        source.Rewritten.Save(writer);
                }
            }
            return graphs.Values.Count(graph => graph != null && graph.Workshop);
        }

        private static GraphSource ResolveGraph(string media, string relative, Dictionary<string, List<GraphSource>> candidates,
            Dictionary<string, string> guids, ISet<string> clips, Dictionary<string, GraphSource> resolved,
            ISet<string> visiting, IList<string> deferred)
        {
            GraphSource result;
            if (resolved.TryGetValue(relative, out result)) return result;
            List<GraphSource> layers;
            if (!candidates.TryGetValue(relative, out layers) || visiting.Count >= 64 || !visiting.Add(relative)) return null;
            for (int index = layers.Count - 1; index >= 0; --index)
            {
                var source = layers[index];
                var document = ReadXml(source.File);
                var root = document.DocumentElement;
                if (source.Workshop)
                {
                    var missing = root.GetElementsByTagName("m_AnimName").Cast<XmlElement>()
                        .Select(node => node.InnerText.Trim()).Where(name => name.Length > 0 && !clips.Contains(name))
                        .Distinct(Paths).ToArray();
                    if (missing.Length != 0)
                    {
                        deferred.Add("Graph needs clips: " + relative + " [" + string.Join(", ", missing) + "]");
                        continue;
                    }
                }
                string reference = root.GetAttribute("x_extends").Trim();
                GraphSource inherited = null;
                if (reference.Length != 0)
                {
                    string target;
                    string destination = Path.Combine(media, relative);
                    bool guid = guids.TryGetValue(reference, out target);
                    if (!guid)
                    {
                        string candidate = Path.GetFullPath(Path.Combine(Path.GetDirectoryName(destination), reference.Replace('/', '\\')));
                        target = candidate.StartsWith(media + "\\", StringComparison.OrdinalIgnoreCase)
                            ? candidate.Substring(media.Length + 1) : "";
                    }
                    inherited = ResolveGraph(media, target, candidates, guids, clips, resolved, visiting, deferred);
                    if (inherited == null)
                    {
                        deferred.Add("Graph needs an inherited file: " + relative + " [" + reference + "]");
                        continue;
                    }
                    if (guid)
                    {
                        var parent = new Uri(Path.Combine(media, target));
                        string path = Uri.UnescapeDataString(new Uri(destination).MakeRelativeUri(parent).ToString());
                        root.SetAttribute("x_extends", path);
                        source.Rewritten = document;
                    }
                }
                if (Under(relative, @"AnimSets\player\actions"))
                    source.ActionNames = PerformingActions(root)
                        .Concat(inherited == null || inherited.ActionNames == null ? new string[0] : inherited.ActionNames).ToArray();
                result = source;
                break;
            }
            visiting.Remove(relative);
            resolved.Add(relative, result);
            return result;
        }

        private static IEnumerable<string> PerformingActions(XmlElement root)
        {
            foreach (XmlElement condition in root.SelectNodes("m_Conditions"))
            {
                var name = condition["m_Name"];
                var type = condition["m_Type"];
                var value = condition["m_Value"] ?? condition["m_StringValue"];
                if (name == null || type == null || value == null || !Paths.Equals(name.InnerText.Trim(), "PerformingAction") ||
                    !(Paths.Equals(type.InnerText.Trim(), "STRING") || Paths.Equals(type.InnerText.Trim(), "STRNEQ"))) continue;
                string action = value.InnerText.Trim();
                if (action.Length != 0 && action != "-" && !action.Any(c => char.IsWhiteSpace(c) || char.IsControl(c)))
                    yield return action;
            }
        }

        private static void StageActionNames(string source, string destination, ISet<string> actions)
        {
            CraftingBake.Copy(source, destination);
            if (actions.Count == 0) return;
            foreach (string line in File.ReadLines(source))
            {
                string[] words = line.Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
                if (words.Length > 2 && words[0] == "action") actions.Remove(words[2]);
            }
            // The baker uses the third word as an allow-list for PerformingAction nodes.
            var appended = actions.OrderBy(name => name, StringComparer.Ordinal)
                .Select(name => "action " + name + " " + name + " - - - - 0 - - - -");
            File.AppendAllText(destination, Environment.NewLine, Utf8);
            File.AppendAllLines(destination, appended, Utf8);
        }

        private sealed class AnimationSet
        {
            internal string Name;
            internal int Start;
            internal int End;
        }

        private static void StageTextClips(KeyValuePair<string, string> file, string clips, ISet<string> fileNames,
            ISet<string> names)
        {
            string text = File.ReadAllText(file.Value);
            if (text.Length < 16 || !text.StartsWith("xof ", StringComparison.Ordinal) ||
                string.CompareOrdinal(text, 8, "txt", 0, 3) != 0)
                throw new InvalidDataException("The animation baker needs a text .x clip.");
            text = DirectXMatrixKeys.Expand(text);

            var sets = new List<AnimationSet>();
            var shared = new StringBuilder();
            int seen = 0;
            foreach (Match candidate in SetHeader.Matches(text))
            {
                if (candidate.Index < seen) continue;
                int end = EndOfSet(text, candidate.Index + candidate.Length);
                shared.Append(text, seen, candidate.Index - seen);
                sets.Add(new AnimationSet { Name = candidate.Groups[1].Value, Start = candidate.Index, End = end });
                seen = end;
            }
            string basename = Path.GetFileNameWithoutExtension(file.Key);
            if (sets.Count == 0)
            {
                throw new InvalidDataException("The clip has no named AnimationSet.");
            }
            shared.Append(text, seen, text.Length - seen);
            string prelude = shared.ToString();
            foreach (var set in sets.Where(value => value.Name.Length != 0 && !fileNames.Contains(value.Name)))
                WriteClip(clips, names, set.Name, prelude, text, set);
            WriteClip(clips, names, basename, prelude, text, sets.FirstOrDefault(value => Paths.Equals(value.Name, basename)) ?? sets[0]);
        }

        private static void WriteClip(string directory, ISet<string> names, string name, string prelude, string source,
            AnimationSet set)
        {
            using (var writer = new StreamWriter(Path.Combine(directory, name + ".x"), false, Utf8))
            {
                writer.WriteLine(prelude);
                writer.Write(source.Substring(set.Start, set.End - set.Start));
                writer.WriteLine();
            }
            names.Add(name);
        }

        private static int EndOfSet(string text, int offset)
        {
            int depth = 1;
            bool quoted = false;
            for (int i = offset; i < text.Length; ++i)
            {
                char current = text[i];
                if (quoted && current == '\\') { ++i; continue; }
                if (current == '"') { quoted = !quoted; continue; }
                if (quoted) continue;
                if (current == '#' || (current == '/' && i + 1 < text.Length && text[i + 1] == '/'))
                {
                    int end = text.IndexOf('\n', i + 1);
                    if (end == -1) break;
                    i = end;
                }
                else if (current == '/' && i + 1 < text.Length && text[i + 1] == '*')
                {
                    int end = text.IndexOf("*/", i + 2, StringComparison.Ordinal);
                    if (end == -1) break;
                    i = end + 1;
                }
                else if (current == '{') ++depth;
                else if (current == '}' && --depth == 0) return i + 1;
            }
            throw new InvalidDataException("An AnimationSet in a Workshop .x file has no closing brace.");
        }

        private static int ValidateOutput(string fork, string output)
        {
            foreach (string file in Outputs)
                if (!File.Exists(Path.Combine(output, file)) || new FileInfo(Path.Combine(output, file)).Length == 0)
                    throw new InvalidDataException("The animation baker did not produce " + file + ".");
            var json = new JavaScriptSerializer { MaxJsonLength = 64 * 1024 * 1024 };
            var graph = json.Deserialize<Dictionary<string, object>>(File.ReadAllText(Path.Combine(output, Graph)));
            object version;
            object variables;
            if (graph == null || !graph.TryGetValue("version", out version) || !Equals(version, 2) ||
                !graph.TryGetValue("vars", out variables) || !(variables is IEnumerable))
                throw new InvalidDataException("The animation baker returned an unsupported player graph.");
            var merged = new HashSet<string>(ForkRuntime.Ef4AnimatorVariableNames(Path.Combine(fork, "pz.exe")), Paths);
            foreach (object variable in (IEnumerable)variables)
            {
                string name = variable as string;
                if (name == null)
                    throw new InvalidDataException("The animation graph contains an invalid variable name.");
                if (name.Length > 0) merged.Add(name);
            }
            return merged.Count;
        }

        private static string[] ProfileRows(string key)
        {
            return Outputs.Select(file => file.Replace('\\', '/'))
                .Select(file => "asset\tdata/" + file + "\tworkshop-bridge/runtime/baked/" + key + "/" + file).ToArray();
        }

        private static string Summary(string directory, bool cached)
        {
            string[] lines = File.ReadLines(Path.Combine(directory, Coverage)).Take(2).ToArray();
            string summary = (cached ? "Reused" : "Baked") + " Workshop animation data with " + lines[0] + ".";
            return lines[1] == "0" ? summary : summary + " " + lines[1] + " inputs need clip conversion. See " + Coverage + ".";
        }
    }
}
