using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    // Keep the launch selection separate from the checkboxes, which may change while the game runs.
    internal sealed class CompatibilityReport
    {
        private const string LastLaunch = "last-launch.txt";
        private const int ContextLimit = 12000;
        private readonly string root;
        private readonly string runtime;
        private readonly string settings;
        private readonly Queue<string> errors = new Queue<string>();
        private string session;
        private string outcome;
        private string build;

        internal CompatibilityReport(string root, string stock, bool local, bool modUi, Catalog catalog, string[] order, string language,
            bool safeVulkan = false, bool olderGpu = false)
        {
            this.root = root;
            runtime = root.Length == 0 ? null : Path.Combine(root, "workshop-bridge", "runtime");
            var text = new StringBuilder();
            text.AppendLine("PZ: RE Workshop Bridge " + Assembly.GetExecutingAssembly().GetName().Version);
            text.AppendLine("Stock " + Clean(stock) + " | Language " + language + " | Local mods " + (local ? "on" : "off") +
                " | Replace fork UI " + (modUi ? "on" : "off") +
                " | Safe Vulkan " + (safeVulkan ? "on" : "off") + " | Older Intel GPU " + (olderGpu ? "on" : "off"));
            text.AppendLine("Mod order (" + order.Length + ")");
            for (int i = 0; i < order.Length; i++)
            {
                string id = order[i];
                var mod = catalog == null ? null : catalog.Mods.FirstOrDefault(m => m.Id == id);
                string detail = mod == null ? "unavailable" :
                    (mod.WorkshopId == null ? (mod.WorkshopDraft ? "draft" : "local") : "Workshop " + mod.WorkshopId) +
                    ", " + mod.ContentVersion +
                    (mod.Requires.Length == 0 ? "" : ", requires " + string.Join(", ", mod.Requires));
                text.AppendLine((i + 1) + ". " + Clean(id + " [" + detail + "]"));
                if (text.Length >= ContextLimit - 500)
                {
                    text.AppendLine("[mod list truncated]");
                    break;
                }
            }
            if (catalog != null && catalog.Warnings.Count > 0)
            {
                var selectedIds = new HashSet<string>(order, StringComparer.OrdinalIgnoreCase);
                var selectedWorkshops = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (var id in order)
                {
                    var mod = catalog.Mods.FirstOrDefault(m => string.Equals(m.Id, id, StringComparison.OrdinalIgnoreCase));
                    if (mod != null && !string.IsNullOrEmpty(mod.WorkshopId))
                        selectedWorkshops.Add(mod.WorkshopId);
                }
                var relevant = order.Length == 0
                    ? catalog.Warnings
                    : catalog.Warnings.Where(w =>
                        selectedIds.Any(id => w.IndexOf(id, StringComparison.OrdinalIgnoreCase) >= 0) ||
                        selectedWorkshops.Any(ws => w.IndexOf(ws, StringComparison.OrdinalIgnoreCase) >= 0));
                foreach (var warning in relevant.Take(3))
                    text.AppendLine("Scan warning - " + Clean(warning));
            }
            settings = text.ToString();
        }

        internal bool Matches(string directory)
        {
            return string.Equals(root, directory, StringComparison.OrdinalIgnoreCase);
        }

        internal void Start(Process game)
        {
            session = Session(game.Id, game.StartTime.ToUniversalTime());
            if (game.StartInfo.RedirectStandardError)
            {
                game.ErrorDataReceived += (sender, args) =>
                {
                    if (string.IsNullOrWhiteSpace(args.Data)) return;
                    lock (errors)
                    {
                        if (errors.Count == 10) errors.Dequeue();
                        errors.Enqueue(Shorten(args.Data, 2048));
                    }
                };
                game.BeginErrorReadLine();
            }
            build = Layout();
            Record("Game started.");
        }

        // The first line also identifies the runtime files that belong to this attempt after a restart.
        private static string Session(int pid, DateTime started)
        {
            return "Session " + pid + " " + started.ToString("O", CultureInfo.InvariantCulture);
        }

        internal void Record(string message)
        {
            if (session == null) session = Session(0, DateTime.UtcNow);
            outcome = Clean(message);
            if (runtime == null || !Directory.Exists(runtime)) return;
            try
            {
                ForkInstall.WriteAtomic(Path.Combine(runtime, LastLaunch), Encoding.UTF8.GetBytes(Context()));
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        private string Context()
        {
            var text = new StringBuilder();
            text.AppendLine(session);
            text.AppendLine(outcome);
            if (build != null) text.AppendLine("Fork build " + build);
            text.Append(settings);
            string[] lines;
            lock (errors) lines = errors.ToArray();
            if (lines.Length > 0)
            {
                text.AppendLine("Recent game diagnostics (stderr)");
                foreach (string line in lines) text.AppendLine(Clean(line));
            }
            return text.ToString();
        }

        private string Layout()
        {
            string layout = Read("layout.txt", 64).Trim();
            return Regex.IsMatch(layout, @"^[0-9a-f]{9}$") ? layout : "unknown";
        }

        internal string Build()
        {
            string context = session == null ? Read(LastLaunch, 65536) : Context();
            string[] lines = context.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
            string[] header = lines.Length == 0 ? new string[0] : lines[0].Split(' ');
            int pid;
            DateTime started;
            var report = new StringBuilder();
            if (header.Length == 3 && header[0] == "Session" && int.TryParse(header[1], out pid) && pid >= 0 &&
                DateTime.TryParseExact(header[2], "O", CultureInfo.InvariantCulture, DateTimeStyles.RoundtripKind, out started))
            {
                foreach (var line in lines) report.AppendLine(Clean(line));
                if (pid == 0) return Shorten(report.ToString(), 30000);
            }
            else
            {
                report.AppendLine("Current selection (no recorded launcher session)");
                report.AppendLine("Fork build " + Layout());
                report.Append(settings);
                pid = 0;
                started = DateTime.MinValue;
            }

            report.AppendLine();
            string log = Read("loaded.tsv", 4 * 1024 * 1024, started);
            bool matches = log.StartsWith("session\t" + pid + "\t", StringComparison.Ordinal);
            if (pid == 0 && log.StartsWith("session\t", StringComparison.Ordinal))
            {
                report.AppendLine("Existing runtime log (may be from a different selection)");
                AppendRuntime(report, log);
            }
            else if (matches)
                AppendRuntime(report, log);
            else
                report.AppendLine("No matching startup report (loaded.tsv is missing, unreadable or from another session).");

            if (pid != 0)
            {
                // The Java logger truncates its file at startup but doesn't record a PID.
                // A different session in loaded.tsv means we can't attribute that file to this launch.
                if (log.Length == 0 || matches)
                {
                    string java = Read(Path.Combine("legacy", "FadedJavaLoader", "logs", "legacy-java.log"), 128 * 1024, started);
                    var recent = java.Split('\n').Reverse();
                    var problems = recent.Where(line => line.Contains("[ERROR]") || line.Contains("[FATAL]") ||
                        line.StartsWith("Caused by:", StringComparison.Ordinal));
                    var warnings = recent.Where(line => line.Contains("[WARN]"));
                    foreach (var line in problems.Concat(warnings).Distinct().Take(6))
                        report.AppendLine("Java log - " + Clean(line));
                }
                foreach (var line in Read("older-gpu.txt", 8192, started).Split('\n').Where(l => l.Trim().Length > 0).Take(8))
                    report.AppendLine("Older GPU mode - " + Clean(line));
                AppendCrash(report, pid, started);
                AppendDevDebugTail(report, started);
            }
            return Shorten(report.ToString(), 30000);
        }

        private void AppendDevDebugTail(StringBuilder report, DateTime started)
        {
            string dbg = Read("dev-debug.log", 32768, started);
            if (string.IsNullOrWhiteSpace(dbg)) return;
            var dbgLines = dbg.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
            if (dbgLines.Length == 0) return;
            report.AppendLine();
            report.AppendLine("Recent Dev Debug trace (last " + Math.Min(25, dbgLines.Length) + " events)");
            int startIdx = Math.Max(0, dbgLines.Length - 25);
            for (int i = startIdx; i < dbgLines.Length; i++)
                report.AppendLine(Clean(dbgLines[i]));
        }

        internal static string ExportDebugBundle(string root, string reportText)
        {
            if (string.IsNullOrWhiteSpace(root))
                throw new InvalidOperationException("Set a valid PZ: RE game folder first.");
            string runtimeDir = Path.Combine(root, "workshop-bridge", "runtime");
            Directory.CreateDirectory(runtimeDir);
            string zipName = "PZRE-Debug-Bundle-" + DateTime.Now.ToString("yyyyMMdd-HHmmss", CultureInfo.InvariantCulture) + ".zip";
            string zipPath = Path.Combine(runtimeDir, zipName);
            using (var fs = new FileStream(zipPath, FileMode.Create, FileAccess.Write, FileShare.None))
            using (var zip = new ZipArchive(fs, ZipArchiveMode.Create))
            {
                AddTextEntry(zip, "compatibility-report.txt", reportText ?? "");
                TryAddFile(zip, Path.Combine(runtimeDir, "last-launch.txt"), "last-launch.txt");
                TryAddFile(zip, Path.Combine(runtimeDir, "loaded.tsv"), "loaded.tsv");
                TryAddFile(zip, Path.Combine(runtimeDir, "dev-debug.log"), "dev-debug.log");
                TryAddFile(zip, Path.Combine(runtimeDir, "mod-profile.txt"), "mod-profile.txt");
                TryAddFile(zip, Path.Combine(runtimeDir, "older-gpu.txt"), "older-gpu.txt");
                TryAddFile(zip, Path.Combine(runtimeDir, "legacy", "FadedJavaLoader", "logs", "legacy-java.log"), "legacy-java.log");

                string crashDir = Path.Combine(root, "logs");
                if (Directory.Exists(crashDir))
                {
                    foreach (string crashFile in Directory.EnumerateFiles(crashDir, "crash_*.txt")
                        .OrderByDescending(File.GetLastWriteTimeUtc).Take(3))
                        TryAddFile(zip, crashFile, "crashes/" + Path.GetFileName(crashFile));
                }

                string mapsDir = Path.Combine(runtimeDir, "baked", "maps");
                if (Directory.Exists(mapsDir))
                {
                    string latestMap = Directory.GetDirectories(mapsDir)
                        .Where(d => !Path.GetFileName(d).StartsWith("stage-", StringComparison.OrdinalIgnoreCase))
                        .OrderByDescending(Directory.GetLastWriteTimeUtc)
                        .FirstOrDefault();
                    if (latestMap != null)
                    {
                        TryAddFile(zip, Path.Combine(latestMap, "pzrbak.log"), "maps/pzrbak.log");
                        TryAddFile(zip, Path.Combine(latestMap, "cell-merge.log"), "maps/cell-merge.log");
                    }
                }
            }
            return zipPath;
        }

        private static void AddTextEntry(ZipArchive zip, string entryName, string content)
        {
            var entry = zip.CreateEntry(entryName, CompressionLevel.Optimal);
            using (var sw = new StreamWriter(entry.Open(), new UTF8Encoding(false)))
                sw.Write(content);
        }

        private static void TryAddFile(ZipArchive zip, string sourcePath, string entryName)
        {
            if (!File.Exists(sourcePath)) return;
            try
            {
                var entry = zip.CreateEntry(entryName, CompressionLevel.Optimal);
                using (var src = new FileStream(sourcePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var dst = entry.Open())
                    src.CopyTo(dst);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        private static void AppendRuntime(StringBuilder report, string log)
        {
            bool ready = false;
            int failures = 0, skipped = 0, lua = 0, java = 0, fallbacks = 0, unbound = 0;
            var examples = new List<string>();
            var seen = new HashSet<string>(StringComparer.Ordinal);
            string last = null;
            using (var reader = new StringReader(log))
            {
                string line;
                while ((line = reader.ReadLine()) != null)
                {
                    string[] row = line.Split('\t');
                    if (row.Length < 3) continue;
                    string kind = row[0];
                    if (kind == "done") ready = true;
                    if (kind == "api-fallback") { fallbacks++; continue; }
                    if (kind == "translate" && row[2] == "fail") { unbound++; continue; }
                    if (kind == "java-skip") skipped++;
                    else if (row[2] == "fail") failures++;
                    else
                    {
                        if (kind == "lua") lua++;
                        if (kind == "java") java++;
                        if (!ready && kind != "session") last = kind + " " + row[1];
                        continue;
                    }
                    if (examples.Count < 20 && seen.Add(line))
                    {
                        string example = Clean(kind + " " + row[1] + " - " + (row.Length > 3 ? row[3] : row[2]));
                        if (!examples.Contains(example)) examples.Add(example);
                    }
                }
            }
            bool truncated = log.Contains("[log truncated]");
            report.AppendLine("Startup " + (ready ? "completed" : truncated ? "unknown" : "incomplete") + " | Lua OK rows " + lua +
                " | Java OK rows " + java + " | Failures " + failures + " | Java skipped " + skipped);
            report.AppendLine("API fallbacks " + fallbacks + " | Unbound translations " + unbound);
            if (!ready && last != null) report.AppendLine("Last successful step - " + Clean(last));
            foreach (string example in examples) report.AppendLine(example);
            if (failures + skipped > examples.Count) report.AppendLine("[repeated or additional rows omitted]");
            if (truncated) report.AppendLine("[log truncated, counts cover excerpts only]");
        }

        private void AppendCrash(StringBuilder report, int pid, DateTime started)
        {
            try
            {
                string folder = Path.Combine(root, "logs");
                if (!Directory.Exists(folder)) return;
                string path = Directory.EnumerateFiles(folder, "crash_*_" + pid + ".txt")
                    .OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault();
                if (path == null) return;
                string crash = Read(path, 16384, started);
                foreach (var line in crash.Split('\n').Select(s => s.Trim()).Where(s =>
                    s.StartsWith("exception ", StringComparison.OrdinalIgnoreCase) || s.StartsWith("#", StringComparison.Ordinal)).Take(6))
                    report.AppendLine("Crash - " + Clean(line));
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        // Never lock the runtime out of its log. Keep startup and the latest events even for a long play session.
        private string Read(string name, int limit, DateTime since = default(DateTime))
        {
            if (runtime == null) return "";
            try
            {
                string path = Path.Combine(runtime, name);
                if (!File.Exists(path) || File.GetLastWriteTimeUtc(path) < since) return "";
                using (var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new BinaryReader(file))
                {
                    long size = file.Length;
                    if (size <= limit)
                        return Encoding.UTF8.GetString(reader.ReadBytes((int)size)).TrimStart('\uFEFF');
                    string head = Encoding.UTF8.GetString(reader.ReadBytes(limit / 2));
                    file.Seek(-limit / 2, SeekOrigin.End);
                    string tail = Encoding.UTF8.GetString(reader.ReadBytes(limit / 2));
                    int split = tail.IndexOf('\n');
                    return head.Substring(0, head.LastIndexOf('\n') + 1) + "[log truncated]\n" +
                        (split < 0 ? "" : tail.Substring(split + 1));
                }
            }
            catch (IOException) { return ""; }
            catch (UnauthorizedAccessException) { return ""; }
        }

        private static string Shorten(string value, int length)
        {
            return value.Length <= length ? value : value.Substring(0, length) + " [truncated]";
        }

        // Lua also shortens source paths to "...<tail>" in error messages.
        private static readonly Regex PathPattern = new Regex(
            @"(?i)(?:jar:)?(?:file:/*)?(?:[a-z]:[\\/]|\\\\|//|/(?:home|users)/|\.\.\.(?=[^:""<>|]*[\\/]))" +
            @"[^""<>|]*?(?:[\\/]([^\\/:*?""<>|]+\.(?:lua|jar|exe|dll|txt|tsv|info|json))\b|(?=[""<>|]|$))");
        private static readonly Regex ModFolder = new Regex(@"(?i)[\\/]mods[\\/]([\w. -]+)[\\/](?:42(?:\.\d+)*|common|media)[\\/]");
        private static readonly Regex PrivateData = new Regex(
            @"(?i)\b(?:bearer\s+|(?:password|passwd|(?:\w+[_-])?token|secret|api[_-]?key|authorization)[""'\s]*[:=]).*$" +
            @"|[\w.+-]{1,64}@[\w.-]+\.\w+|\b7656119\d{10}\b|\b[1-9]\d{0,2}(?:\.\d{1,3}){3}\b");

        private static string Clean(string value)
        {
            string line = Shorten(value, 2048).Replace('\0', ' ').Replace('\r', ' ').Replace('\n', ' ').Replace('\t', ' ').Trim();
            line = PrivateData.Replace(line, "[redacted]");
            line = PathPattern.Replace(line, match =>
            {
                if (!match.Groups[1].Success) return "[path]";
                var mod = ModFolder.Match(match.Value);
                return (mod.Success ? mod.Groups[1].Value : "[path]") + "/" + match.Groups[1].Value;
            });
            return Shorten(line, 400);
        }
    }
}
