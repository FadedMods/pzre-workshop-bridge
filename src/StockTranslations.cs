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
        private static readonly string[] Files = {
            "Tooltip", "IG_UI", "Farming", "ContextMenu", "SurvivalGuide", "UI", "Moodles", "Sandbox",
            "Challenge", "Stash", "MakeUp", "GameSound", "DynamicRadio", "Recorded_Media", "SurvivorNames",
            "Attributes", "Fluids", "Print_Media", "Print_Text", "Entity", "RadioData", "BodyParts", "MapLabel", "Credits", "ItemName"
        };
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);
        private const int Magic = 0x31545a50;

        internal static string Prepare(string runtimeFolder, Catalog catalog, IEnumerable<WorkshopMod> mods)
        {
            var data = new Dictionary<string, string>(StringComparer.Ordinal);
            var json = new JavaScriptSerializer { MaxJsonLength = 16 * 1024 * 1024 };
            string stock = catalog.StockFolders().FirstOrDefault(folder => Directory.Exists(English(folder)));
            if (stock != null)
                ReadDirectory(English(stock), data, json);
            foreach (var mod in mods)
            {
                ReadDirectory(English(Path.Combine(mod.Folder, "common")), data, json);
                if (mod.ContentVersion != "common")
                    ReadDirectory(English(Path.Combine(mod.Folder, mod.ContentVersion)), data, json);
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

        private static string English(string root)
        {
            return Path.Combine(root, @"media\lua\shared\Translate\EN");
        }

        private static void ReadDirectory(string directory, Dictionary<string, string> data, JavaScriptSerializer json)
        {
            foreach (string name in Files)
            {
                string path = Path.Combine(directory, name + ".json");
                if (!File.Exists(path))
                    continue;
                Dictionary<string, object> entries;
                try { entries = json.DeserializeObject(File.ReadAllText(path, Utf8)) as Dictionary<string, object>; }
                catch (ArgumentException) { continue; }
                catch (InvalidOperationException) { continue; }
                if (entries == null)
                    continue;
                foreach (var entry in entries)
                {
                    string value = entry.Value as string;
                    if (value != null && (value.Length > 0 || !data.ContainsKey(entry.Key)))
                        data[entry.Key] = value;
                }
            }
        }

        private static void WriteString(BinaryWriter writer, string value)
        {
            byte[] bytes = Utf8.GetBytes(value);
            writer.Write(bytes.Length);
            writer.Write(bytes);
        }
    }
}
