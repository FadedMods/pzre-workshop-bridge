using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

namespace PzreWorkshopBridge
{
    internal sealed class BinaryAnimationImport
    {
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false);
        private static readonly Regex OutputName = new Regex(@"^[0-9]+-[0-9]+\.x$", RegexOptions.CultureInvariant);
        private static readonly Regex Alias = new Regex(@"^[A-Za-z0-9_.-]+$", RegexOptions.CultureInvariant);
        private readonly string java;
        private readonly string gameJar;
        private readonly string nativeLibrary;
        private readonly string humanMesh;

        internal sealed class Clip
        {
            internal string Name;
            internal string File;
        }

        private BinaryAnimationImport(string java, string gameJar, string nativeLibrary, string humanMesh)
        {
            this.java = java;
            this.gameJar = gameJar;
            this.nativeLibrary = nativeLibrary;
            this.humanMesh = humanMesh;
        }

        internal static BinaryAnimationImport Find(string stockMedia)
        {
            string game = Path.GetDirectoryName(stockMedia);
            string localJava = Path.Combine(game, @"jre64\bin\java.exe");
            string javaHome = Environment.GetEnvironmentVariable("JAVA_HOME");
            string java = new[] { localJava, string.IsNullOrEmpty(javaHome) ? null : Path.Combine(javaHome, @"bin\java.exe") }
                .FirstOrDefault(File.Exists);
            string jar = Path.Combine(game, "projectzomboid.jar");
            string library = Path.Combine(game, "jassimp64.dll");
            string mesh = Path.Combine(stockMedia, @"models_X\Skinned\MaleBody.x");
            return java == null || !File.Exists(jar) || !File.Exists(library) || !File.Exists(mesh)
                ? null : new BinaryAnimationImport(java, jar, library, mesh);
        }

        internal IEnumerable<KeyValuePair<string, string>> Dependencies(IEnumerable<KeyValuePair<string, string>> clips)
        {
            yield return new KeyValuePair<string, string>("animation/import/java.exe", java);
            yield return new KeyValuePair<string, string>("animation/import/projectzomboid.jar", gameJar);
            yield return new KeyValuePair<string, string>("animation/import/jassimp64.dll", nativeLibrary);
            yield return new KeyValuePair<string, string>("animation/import/MaleBody.x", humanMesh);
            foreach (var clip in clips.Where(file => Paths.Equals(Path.GetExtension(file.Value), ".gltf")))
                foreach (var dependency in GltfDependencies(clip.Value))
                    yield return new KeyValuePair<string, string>(clip.Key + ":" + dependency.Key, dependency.Value);
        }

        private static IEnumerable<KeyValuePair<string, string>> GltfDependencies(string file)
        {
            Dictionary<string, object> json;
            try
            {
                var parser = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                json = parser.Deserialize<Dictionary<string, object>>(File.ReadAllText(file));
            }
            catch (ArgumentException) { yield break; }
            catch (InvalidOperationException) { yield break; }
            if (json == null) yield break;
            var baseUri = new Uri(Path.GetFullPath(file));
            foreach (string section in new[] { "buffers", "images" })
            {
                object items;
                if (!json.TryGetValue(section, out items) || !(items is IEnumerable)) continue;
                foreach (var item in ((IEnumerable)items).OfType<IDictionary<string, object>>())
                {
                    object literal;
                    Uri uri;
                    if (item.TryGetValue("uri", out literal) && literal is string &&
                        Uri.TryCreate(baseUri, (string)literal, out uri) && uri.IsFile && !uri.IsUnc && File.Exists(uri.LocalPath))
                        yield return new KeyValuePair<string, string>((string)literal, uri.LocalPath);
                }
            }
        }

        internal Dictionary<string, Clip[]> Convert(string stage, KeyValuePair<string, string>[] inputs,
            byte[] adapter, string log, IList<string> deferred)
        {
            var files = inputs.Select(file => file.Value).Distinct(Paths).ToArray();
            var results = new Dictionary<string, Clip[]>(Paths);
            if (files.Length == 0) return results;
            string jobs = Path.Combine(stage, "clip-jobs.txt");
            string importer = Path.Combine(stage, "import.jar");
            string output = Path.Combine(stage, "converted");
            File.WriteAllLines(jobs, files, Utf8);
            File.WriteAllBytes(importer, adapter);
            var start = new ProcessStartInfo(java) {
                Arguments = "--enable-native-access=ALL-UNNAMED -Duser.home=" + Quote(stage) + " -Djava.io.tmpdir=" + Quote(stage) +
                    " -cp " + Quote(importer + ";" + gameJar) +
                    " pzre.animation.WorkshopAnimationImport " +
                    Quote(nativeLibrary) + " " + Quote(humanMesh) + " " + Quote(jobs) + " " + Quote(output),
                WorkingDirectory = stage,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Utf8,
                StandardErrorEncoding = Utf8
            };
            CraftingBake.RunAssetCompiler(start, log, 900000, "The stock animation importer");

            var clips = new List<Clip>[files.Length];
            var labels = inputs.ToLookup(file => file.Value, file => file.Key, Paths);
            foreach (string line in File.ReadLines(Path.Combine(output, "clips.tsv"), Utf8))
            {
                string[] parts = line.Split('\t');
                int index;
                if (parts.Length != 4 || !int.TryParse(parts[0], NumberStyles.None, CultureInfo.InvariantCulture, out index) ||
                    index < 0 || index >= files.Length)
                    throw new InvalidDataException("The stock importer returned an invalid manifest row.");
                if (parts[1] == "clip" && OutputName.IsMatch(parts[2]) &&
                    parts[2].StartsWith(parts[0] + "-", StringComparison.Ordinal))
                {
                    string path = Path.Combine(output, parts[2]);
                    if (!File.Exists(path))
                        throw new InvalidDataException("A converted animation is missing from the import folder.");
                    if (clips[index] == null) clips[index] = new List<Clip>();
                    clips[index].Add(new Clip { Name = parts[3], File = path });
                }
                else if (parts[1] == "error" || parts[1] == "clip-error")
                {
                    string error = parts[1] == "clip-error" ? parts[2] + ". " + parts[3] : parts[3];
                    deferred.Add("Clip needs conversion: " + labels[files[index]].First() + " [" + error + "]");
                }
                else
                    throw new InvalidDataException("The stock importer returned an unknown manifest entry.");
            }

            for (int i = 0; i < files.Length; i++)
            {
                var list = clips[i];
                if (list == null) continue;
                string stem = Path.GetFileNameWithoutExtension(files[i]);
                Clip chosen = list.LastOrDefault(clip => Paths.Equals(clip.Name, stem));
                if (chosen == null)
                {
                    // The file and authored action can have different prefixes, as in CC_brushmop.
                    string action = stem.Substring(stem.LastIndexOf('_') + 1);
                    var matches = list.Where(clip => Alias.IsMatch(clip.Name) &&
                        Paths.Equals(clip.Name.Substring(clip.Name.LastIndexOf('_') + 1), action)).ToArray();
                    if (matches.Length == 1) chosen = matches[0];
                }
                // Blender exports can include stashed takes ahead of the active action.
                if (chosen == null) chosen = list.LastOrDefault(clip => Alias.IsMatch(clip.Name));
                if (chosen == null && list.Count == 1) chosen = list[0];
                var pairs = list.Where(clip => Alias.IsMatch(clip.Name) && !Paths.Equals(clip.Name, stem)).ToList();
                if (chosen != null) pairs.Add(new Clip { Name = stem, File = chosen.File });
                if (pairs.Count == 0)
                    deferred.Add("Clip needs conversion: " + labels[files[i]].First() + " [No named action can be staged for this file.]");
                else
                    results[files[i]] = pairs.ToArray();
            }
            return results;
        }

        private static string Quote(string value)
        {
            return "\"" + value + "\"";
        }
    }
}
