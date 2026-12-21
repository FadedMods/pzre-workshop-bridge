using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

namespace PzreWorkshopBridge
{
    internal static class StockTranslations
    {
        internal static readonly string[] Codes = { "EN", "RU", "PL", "CN", "DE", "ES" };
        internal static readonly string[] Names = { "English", "Русский", "Polski", "简体中文", "Deutsch", "Español" };
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);
        private const int Magic = 0x31545a50;

        internal static string Prepare(string runtimeFolder, Catalog catalog, IEnumerable<WorkshopMod> mods, string language, out Dictionary<string, string> localized)
        {
            var data = new Dictionary<string, string>(StringComparer.Ordinal);
            var json = new JavaScriptSerializer { MaxJsonLength = 16 * 1024 * 1024 };
            var roots = new List<string>();
            string stock = catalog.StockFolders().FirstOrDefault(folder => Directory.Exists(DirectoryFor(folder, "EN")));
            if (stock != null) roots.Add(stock);
            foreach (var mod in mods)
            {
                roots.Add(Path.Combine(mod.Folder, "common"));
                if (mod.ContentVersion != "common") roots.Add(Path.Combine(mod.Folder, mod.ContentVersion));
            }
            foreach (string root in roots) ReadDirectory(DirectoryFor(root, "EN"), data, json);
            localized = new Dictionary<string, string>(StringComparer.Ordinal);
            if (language != "EN")
            {
                using (var stream = typeof(StockTranslations).Assembly.GetManifestResourceStream("Pzre.ForkUi"))
                using (var reader = new StreamReader(stream, Utf8))
                {
                    int column = Array.IndexOf(reader.ReadLine().Split('\t'), language);
                    string row;
                    while ((row = reader.ReadLine()) != null)
                    {
                        var fields = row.Split('\t');
                        if (fields.Length > column && column > 0) localized[fields[0]] = fields[column];
                    }
                }
                foreach (string root in roots) ReadDirectory(DirectoryFor(root, language), localized, json);
                // Native radio and character files sometimes contain English literals instead of IDs.
                var literals = new Dictionary<string, string>();
                var targets = new HashSet<string>(localized.Values, StringComparer.Ordinal);
                foreach (var pair in data)
                {
                    string domain = pair.Key.StartsWith("RD_") ? "radio" : pair.Key.StartsWith("RM_") ? "media" :
                        pair.Key.StartsWith("Fluid_Container_") ? "container" :
                        pair.Key.StartsWith("IGUI_ItemCat_") ? "category" :
                        pair.Key.StartsWith("UI_trait") || pair.Key.StartsWith("UI_prof") ? "skill" : null;
                    string value, previous;
                    if (!localized.TryGetValue(pair.Key, out value)) continue;
                    // Only unambiguous labels. Never substitute individual words in a sentence.
                    if (domain == null && (pair.Key.StartsWith("UI_") || pair.Key.StartsWith("IGUI_") ||
                        pair.Key.StartsWith("ContextMenu_") || pair.Key.StartsWith("Tooltip_")) &&
                        pair.Value.Length >= 3 && pair.Value.Length <= 256 && !targets.Contains(pair.Value) &&
                        Safe(pair.Value) && Safe(value) && pair.Value.IndexOfAny(new[] { '%', '<', '{' }) < 0 &&
                        value.IndexOfAny(new[] { '%', '<', '{' }) < 0)
                        domain = "display";
                    if (domain == null) continue;
                    string key = domain + ":" + pair.Value;
                    literals[key] = literals.TryGetValue(key, out previous) && previous != value ? null : value;
                }
                foreach (var pair in localized) data[pair.Key] = pair.Value;
                foreach (var pair in literals) if (pair.Value != null) localized[pair.Key] = pair.Value;
                using (var stream = typeof(StockTranslations).Assembly.GetManifestResourceStream("Pzre.DisplayLabels"))
                using (var reader = new StreamReader(stream, Utf8))
                {
                    int column = Array.IndexOf(reader.ReadLine().Split('\t'), language);
                    string line;
                    while ((line = reader.ReadLine()) != null)
                    {
                        var cells = line.Split('\t');
                        if (column < 1 || cells.Length != Codes.Length || string.IsNullOrWhiteSpace(cells[column]))
                            throw new InvalidDataException("Missing display translation for " + cells[0]);
                        localized["display:" + cells[0]] = cells[column];
                    }
                }
                foreach (var category in literals.Where(p => p.Key.StartsWith("category:") && p.Value != null))
                    localized["display:Category: " + category.Key.Substring(9)] = localized["display:Category:"] + " " + category.Value;
            }
            if (data.Count == 0)
                return null;
            byte[] bytes;
            using (var output = new MemoryStream())
            {
                using (var writer = new BinaryWriter(output, Utf8, true))
                {
                    writer.Write(Magic);
                    writer.Write(data.Count);
                    foreach (var entry in data.OrderBy(pair => pair.Key, StringComparer.Ordinal))
                    {
                        WriteString(writer, entry.Key);
                        WriteString(writer, entry.Value);
                    }
                }
                bytes = output.ToArray();
            }
            string address;
            using (var sha = SHA256.Create())
                address = BitConverter.ToString(sha.ComputeHash(bytes)).Replace("-", "");
            string folderPath = Path.Combine(runtimeFolder, "translations");
            Directory.CreateDirectory(folderPath);
            string result = Path.Combine(folderPath, address + ".bin");
            if (!File.Exists(result))
                ForkInstall.WriteAtomic(result, bytes);
            return result;
        }

        private static string DirectoryFor(string root, string code)
        {
            return Path.Combine(root, @"media\lua\shared\Translate", code);
        }

        private static void ReadDirectory(string directory, Dictionary<string, string> data, JavaScriptSerializer json)
        {
            if (!Directory.Exists(directory)) return;
            foreach (string path in Directory.GetFiles(directory, "*.json").OrderBy(p => p, StringComparer.OrdinalIgnoreCase))
            {
                string name = Path.GetFileNameWithoutExtension(path);
                if (name.Equals("language", StringComparison.OrdinalIgnoreCase)) continue;
                string prefix = name == "Recipes" ? "Recipe_" : name == "Moveables" ? "Moveable_" : "";
                Dictionary<string, object> entries;
                try { entries = json.DeserializeObject(File.ReadAllText(path, Utf8)) as Dictionary<string, object>; }
                catch (ArgumentException) { continue; }
                catch (InvalidOperationException) { continue; }
                if (entries == null)
                    continue;
                foreach (var entry in entries)
                {
                    string value = entry.Value as string;
                    if (string.IsNullOrWhiteSpace(value)) continue;
                    string key = entry.Key.StartsWith(prefix, StringComparison.Ordinal) ? entry.Key : prefix + entry.Key;
                    data[key] = value;
                }
            }
        }

        // Apply names after the normal item bake, including items aliased by a mod's module.
        internal static void LocalizeAssets(string root, List<string> rows, Dictionary<string, string> data)
        {
            Stage(root, rows, "display.tsv", "asset\tbridge/display.tsv\t", -1,
                data.Where(p => p.Key.StartsWith("display:", StringComparison.Ordinal) && Safe(p.Key) && Safe(p.Value))
                    .OrderBy(p => p.Key, StringComparer.Ordinal).Select(p => p.Key.Substring(8) + "\t" + p.Value).ToArray());
            const string overrides = "pzre/texts/ui.json";
            string path = Path.Combine(root, overrides);
            if (File.Exists(path))
            {
                var json = new JavaScriptSerializer();
                var sections = json.Deserialize<Dictionary<string, Dictionary<string, string>>>(File.ReadAllText(path, Utf8));
                foreach (var section in sections.Values)
                    foreach (string id in section.Keys.ToArray())
                    {
                        string label;
                        if (data.TryGetValue(id, out label)) section[id] = label;
                    }
                Stage(root, rows, overrides, "asset\t" + overrides + "\t", -1, new[] { json.Serialize(sections) });
            }
            var ids = new Dictionary<string, string>();
            foreach (var row in rows.Where(row => row.StartsWith("item-module\t", StringComparison.Ordinal)))
            {
                var fields = row.Split('\t');
                ids[fields[1]] = fields[2] + "." + fields[3];
            }
            foreach (string file in new[] { "textures/ui/game_ui.txt", "items/items.txt", "items/fluids.txt", "radio/media.txt",
                "radio/radio.txt", "vehicles/names.txt", "skills/skills.txt" })
            {
                string asset = "asset\tdata/" + file + "\t";
                int index = rows.FindIndex(row => row.StartsWith(asset, StringComparison.Ordinal));
                string source = Path.Combine(root, index < 0 ? "data/" + file : rows[index].Substring(asset.Length));
                if (!File.Exists(source)) continue;
                string[] lines = File.ReadAllLines(source, Utf8);
                bool changed = false;
                for (int i = 0; i < lines.Length; i++)
                {
                    string line = lines[i];
                    if (line.Length == 0 || line[0] == '#') continue;
                    string translated = TranslateRow(file, line, ids, data);
                    if (line == translated) continue;
                    lines[i] = translated;
                    changed = true;
                }
                if (changed) Stage(root, rows, file, asset, index, lines);
            }
        }

        private static string TranslateRow(string file, string line, Dictionary<string, string> ids, Dictionary<string, string> data)
        {
            string key = null, value;
            if (file == "textures/ui/game_ui.txt")
            {
                if (!line.StartsWith("text ", StringComparison.Ordinal)) return line;
                int split = line.IndexOf(' ', 5);
                if (split < 6) return line;
                key = line.Substring(5, split - 5);
                // Compact variants for the narrow character column.
                if (key == "IGUI_Gametime_hours" && data.TryGetValue(key, out value) && value == "godzin(y)")
                    return line.Substring(0, split + 1) + "godz.";
                if (key == "IGUI_Hair_Bald" && data.TryGetValue(key, out value) && value == "Лысина")
                    return line.Substring(0, split + 1) + "Нет";
                if (key == "IGUI_char_HairStyle" && data.TryGetValue(key, out value) && value == "Причёска")
                    return line.Substring(0, split + 1) + "Волосы";
                if (!data.TryGetValue(key, out value) && !data.TryGetValue("Recipe_" + key, out value) &&
                    !data.TryGetValue("Moveable_" + key, out value)) return line;
                if (value.Contains("\0")) return line;
                return line.Substring(0, split + 1) + value.Replace("\r", "").Replace("\n", "<br>").Replace('\t', ' ');
            }
            string separator = "\t";
            int count = int.MaxValue;
            if (file == "vehicles/names.txt") { separator = " "; count = 2; }
            if (file == "skills/skills.txt")
            {
                if (line.StartsWith("skill ")) { separator = " "; count = 26; }
                else if (line.StartsWith("trait ") || line.StartsWith("profession ")) separator = " | ";
                else return line;
            }
            var fields = line.Split(new[] { separator }, count, StringSplitOptions.None);
            int target = fields.Length - 1;
            if (separator == " | ")
            {
                for (int i = 1; i < fields.Length; i++)
                    if (data.TryGetValue("skill:" + fields[i], out value) && Safe(value)) fields[i] = value;
                return string.Join(separator, fields);
            }
            if (file == "items/items.txt" && fields.Length >= 6)
            {
                if (!ids.TryGetValue(fields[0], out key)) key = "Base." + fields[0];
                if (!data.ContainsKey(key)) key = "ItemName_" + key;
                target = 5;
                for (int i = 6; i < fields.Length; i++)
                {
                    const string prefix = "fluid_cname=";
                    string container;
                    if (fields[i].StartsWith(prefix, StringComparison.Ordinal) &&
                        data.TryGetValue("container:" + fields[i].Substring(prefix.Length), out container) && Safe(container))
                        fields[i] = prefix + container;
                }
                if (!data.ContainsKey(key)) return string.Join(separator, fields);
            }
            else if (file == "items/fluids.txt" && fields.Length >= 2) { key = "Fluid_Name_" + fields[0]; target = 1; }
            else if (file == "vehicles/names.txt" && fields.Length == 2) key = "IGUI_VehicleName" + fields[0];
            else if (file == "radio/radio.txt" && fields[0] == "line" && fields.Length == 7) key = "radio:" + fields[target];
            else if (file == "radio/media.txt" && fields[0] == "mline" && fields.Length == 7) key = fields[1];
            else if (file == "radio/media.txt" && (fields[0] == "title" || fields[0] == "subtitle" || fields[0] == "name") && fields.Length == 2)
                key = "media:" + fields[1];
            else if (file == "skills/skills.txt" && fields.Length == 26) key = "IGUI_perks_" + fields[2];
            if (key == null || !data.TryGetValue(key, out value) || !Safe(value)) return line;
            fields[target] = value;
            return string.Join(separator, fields);
        }

        private static bool Safe(string value)
        {
            return value.IndexOfAny(new[] { '\t', '\n', '\r', '\0', '|' }) < 0;
        }

        private static void Stage(string root, List<string> rows, string file, string asset, int index, string[] lines)
        {
            byte[] bytes = Utf8.GetBytes(string.Join("\n", lines) + "\n");
            string relative = "workshop-bridge/runtime/baked/locale-" + ForkInstall.Hash(bytes) + "/" + file;
            string path = Path.Combine(root, relative);
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            if (!File.Exists(path)) ForkInstall.WriteAtomic(path, bytes);
            if (index < 0) rows.Add(asset + relative);
            else rows[index] = asset + relative;
        }

        private static void WriteString(BinaryWriter writer, string value)
        {
            byte[] bytes = Utf8.GetBytes(value);
            writer.Write(bytes.Length);
            writer.Write(bytes);
        }
    }
}
