using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    internal static class LauncherOrder
    {
        static void Check(bool condition, string message)
        {
            if (!condition) throw new InvalidOperationException(message);
        }

        static T Field<T>(BridgeWindow form, string name)
        {
            return (T)typeof(BridgeWindow).GetField(name, BindingFlags.NonPublic | BindingFlags.Instance).GetValue(form);
        }

        static void Invoke(BridgeWindow form, string name, params object[] args)
        {
            typeof(BridgeWindow).GetMethod(name, BindingFlags.NonPublic | BindingFlags.Instance).Invoke(form, args);
        }

        static void Add(string dir, string id, string fields)
        {
            var path = Path.Combine(dir, id, "42");
            Directory.CreateDirectory(path);
            File.WriteAllText(Path.Combine(path, "mod.info"), "name=" + id + "\nid=" + id + "\n" + fields);
        }

        static string Report(BridgeWindow window)
        {
            var method = typeof(BridgeWindow).GetMethod("BuildReport", BindingFlags.NonPublic | BindingFlags.Instance);
            return ((Task<string>)method.Invoke(window, null)).GetAwaiter().GetResult();
        }

        static void CheckReports(BridgeWindow window, string root)
        {
            string runtime = Path.Combine(root, "workshop-bridge", "runtime");
            Directory.CreateDirectory(runtime);
            string layout = Path.Combine(runtime, "layout.txt");
            File.WriteAllText(layout, "1b6561cfb\r\n");
            string loaded = Path.Combine(runtime, "loaded.tsv");
            File.WriteAllText(loaded, "session\t0\tok\tstarted\nlua\tPreviousGame\tfail\tWrong failure\ndone\tready\tok\tok\n");
            var java = Path.Combine(runtime, "legacy", "FadedJavaLoader", "logs", "legacy-java.log");
            Directory.CreateDirectory(Path.GetDirectoryName(java));
            File.WriteAllText(java, "[ERROR] PreviousGame\n");
            File.SetLastWriteTimeUtc(java, DateTime.UtcNow.AddMinutes(-5));
            Field<TextBox>(window, "fork").Text = root;
            Field<CheckBox>(window, "replaceNativeUi").Checked = true;
            var status = Field<Label>(window, "status");
            var info = new ProcessStartInfo(Application.ExecutablePath, "--exit-early") {
                WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true
            };
            var game = Process.Start(info);
            int pid = game.Id;
            Invoke(window, "WatchReport", root, game);
            var timer = Stopwatch.StartNew();
            while (Field<Process>(window, "reportProcess") != null && timer.ElapsedMilliseconds < 5000)
            {
                Application.DoEvents();
                System.Threading.Thread.Sleep(10);
            }
            Check(status.Text.Contains("Exit code 1"), "Early exit disappeared from the status bar");
            File.WriteAllText(layout, "a56fb6516\r\n");
            string crashes = Directory.CreateDirectory(Path.Combine(root, "logs")).FullName;
            File.WriteAllText(Path.Combine(crashes, "crash_2026-01-01_" + pid + ".txt"),
                "player at square 1 2 3\nexception 0xC0000005 access violation\n\t#0 pz-workshop.exe+0x1234\n");
            File.WriteAllText(Path.Combine(crashes, "crash_2026-01-01_" + pid + ".dmp"), "exception private dump");
            Invoke(window, "UpdateChecks", (object)new string[0]);
            string text = Report(window);
            Check(text.Contains("Exit code 1") && text.Contains("1b6561cfb") && text.Contains("42.23.0") &&
                text.Contains("Addon") && text.Contains("Library") && text.IndexOf("Library") < text.IndexOf("Middle") &&
                text.Contains("Startup probe failed") && !text.Contains("PreviousGame"), "Wrong launch context: " + text);
            Check(text.Contains("0xC0000005") && text.Contains("+0x1234") && !text.Contains("player at") &&
                !text.Contains("private dump"), "Crash files must only contribute the exception and stack");
            Check(!text.Contains("PrivateName") && !text.Contains("secret-value"), "Sensitive stderr");
            using (var reopened = new BridgeWindow())
            {
                Field<TextBox>(reopened, "fork").Text = root;
                Check(Report(reopened).Contains("Exit code 1"), "Lost the last exit on reopening");
            }
            string header = "session\t" + pid + "\tok\tstarted\n";
            string failure = "lua\tOnInit (C:\\Users\\O'PrivateName\\Downloads\\mods\\Addon\\42\\media\\lua\\Bad.lua)" +
                "\tfail\t...PrivateName\\Zomboid\\mods\\Addon\\42\\media\\lua\\Bad.lua:13: missing function\n";
            File.WriteAllText(loaded, header + failure + "java-skip\tLegacyJar\tok\tMissing loader\n");
            File.SetLastWriteTimeUtc(loaded, DateTime.UtcNow.AddDays(-2));
            Check(!Report(window).Contains("Bad.lua"), "A reused PID pulled in an old log");
            File.SetLastWriteTimeUtc(loaded, DateTime.UtcNow);
            text = Report(window);
            Check(text.Contains("Addon/Bad.lua") && text.Contains("Bad.lua:13") && text.Contains("LegacyJar") && !text.Contains("PrivateName") &&
                !text.Contains("Downloads"), "Partial startup details or path redaction");
            File.AppendAllText(loaded, "done\tready\tok\tok\n" + string.Concat(Enumerable.Repeat(failure, 5000)) +
                "runtime\tLua host\tfail\tAfter startup\n");
            File.WriteAllText(java, "[INFO] private chat\n[ERROR] MissingClass at file:/C:/Users/PrivateName/plugin.jar\n" +
                "[WARN] user@example.com via 192.168.1.5:9020 access_token=secret-value\n" +
                string.Concat(Enumerable.Repeat("[WARN] noisy\n", 8)));
            using (File.Open(loaded, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite))
                text = Report(window);
            Check(text.Contains("After startup") && text.Contains("MissingClass") && !text.Contains("private chat") &&
                !text.Contains("PrivateName") && !text.Contains("192.168") && !text.Contains("secret-value") &&
                !text.Contains("user@example") && text.Length < 32000, "Wrong or unbounded runtime log");
            using (File.Open(loaded, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
                Check(Report(window).Contains("Exit code 1"), "Locked report hid launcher diagnostics");
            File.WriteAllText(loaded, header + failure + "done\tready\tok\tok\n" + new string('x', 5 * 1024 * 1024) +
                "\nruntime\tLastEntry\tfail\tRecent failure\n");
            text = Report(window);
            Check(text.Contains("LastEntry") && text.Contains("Bad.lua:13") && text.Contains("truncated"),
                "Missing the first or last rows of a large session");
            File.WriteAllText(loaded, "session\t999999\tok\tstarted\n");
            Check(!Report(window).Contains("MissingClass"), "Java errors leaked from another session");
            Field<TextBox>(window, "fork").Text = Path.Combine(root, "DifferentFork");
            Check(!Report(window).Contains("Addon"), "Launch leaked between fork folders");
            Field<TextBox>(window, "fork").Text = "\"C:\\Users\\PrivateName\\missing folder\"";
            var prepare = typeof(BridgeWindow).GetMethod("PrepareSelection", BindingFlags.NonPublic | BindingFlags.Instance);
            var task = (Task)prepare.Invoke(window, new object[] { true });
            while (!task.IsCompleted) Application.DoEvents();
            task.GetAwaiter().GetResult();
            text = Report(window);
            Check(text.Contains("Launch failed") && !text.Contains("PrivateName") && !text.Contains("Exit code 1"),
                "Missing launcher error before the game started");
            Console.WriteLine("Passed launch diagnostics, stale reports, partial startup, redaction and log limits.");
        }

        static void CheckProfileSummary()
        {
            var method = typeof(BridgeWindow).GetMethod("ProfileSummary", BindingFlags.NonPublic | BindingFlags.Static);
            Func<string, Control> parse = text => (Control)method.Invoke(null, new object[] { text });
            Check(parse("Gameplay   0 frames   0.000 FPS") == null, "Startup should open as text");
            const string report = "Gameplay   10 frames   40.000 FPS   6 frames over 16.67 ms   0 missed timings\r\n" +
                "Mean ms/frame   native play 3.200   bridge 17.125   Lua events 15.250   Lua UI 1.875   Java 0.000\r\n" +
                "GAMEPLAY  |  Ranked by total Lua time in ms\r\n" +
                "  9.100  19.200  10  8.000  91.000  20   A Mod  |  OnTick A.lua:1\r\n" +
                "  2.000  20.000  1  20.000  20.000  1   B  |  EveryOneMinute B.lua:5\r\n";
            const string api = "GAMEPLAY API  |  Native memory checks\r\n  0.800  3.000  30  1280   A Mod\r\n";
            foreach (var extra in new[] { "", api })
            using (var summary = parse(report + extra + "STARTUP AND WORLD ENTRY  |  Bridge startup stages (ms)\r\n"))
            {
                var table = summary.Controls.OfType<DataGridView>().Single();
                Check(table.RowCount == 2 && (string)table.Rows[0].Cells[0].Value == "A Mod", "Average ranking");
                Check(table.Columns[4].Visible == (extra != ""), "Optional API data");
                if (extra != "") Check((long)table.Rows[0].Cells[5].Value == 1280 && (double)table.Rows[0].Cells[4].Value == 0.8, "Query data");
                table.Sort(table.Columns[2], System.ComponentModel.ListSortDirection.Descending);
                Check((string)table.Rows[0].Cells[0].Value == "B", "Spike ranking");
            }
            Console.WriteLine("Passed startup, legacy and API profile summaries and numeric sorting.");
        }

        [STAThread]
        public static void Main(string[] args)
        {
            if (args[0] == "--exit-early")
            {
                Console.Error.WriteLine(@"Startup probe failed at C:\Users\PrivateName\Game Data\pz.exe token=secret-value");
                Environment.ExitCode = 1;
                return;
            }
            CheckProfileSummary();
            string path = args[0];
            Directory.CreateDirectory(path);
            Add(path, "Library", "");
            Add(path, "Middle", "require=\\Library");
            Add(path, "Addon", "require=Middle\nloadModAfter=Optional;\\Other\nloadModAfter=Third");
            Add(path, "Other", "require=Library");
            Add(path, "Third", "loadModBefore=\\Other");
            Add(path, "Optional", "");
            Add(path, "Missing", "require=Gone");
            Add(path, "CycleA", "require=CycleB");
            Add(path, "CycleB", "require=CycleA");
            Add(path, "Conflict", "require=Library\nloadModBefore=Library");
            var catalog = Catalog.Scan("42.23.0", args[1], new[] { Path.Combine(path, "Empty") }, new[] { path });
            var mods = catalog.Mods.ToDictionary(m => m.Id);
            Check(mods["Missing"].RuntimeBlocker != null && mods["CycleA"].RuntimeBlocker != null, "missing/cycle");
            Check(mods["Addon"].LoadModAfter.Length == 3, "manifest lists");
            using (var window = new BridgeWindow())
            {
                var handle = window.Handle;
                var profiling = Field<CheckBox>(window, "profileMods");
                var view = Field<Button>(window, "viewProfile");
                Check(!profiling.Checked && profiling.Enabled, "Profiling must start off");
                Check(!profiling.Bounds.IntersectsWith(view.Bounds) && view.Right <= view.Parent.ClientSize.Width,
                    "Profiler controls overlap or extend outside the launcher");
                var grid = Field<DataGridView>(window, "grid");
                var rows = Field<Dictionary<string,DataGridViewRow>>(window, "modRows");
                var line = Field<Label>(window, "dependencies");
                Func<string> order = () => string.Join(",", Field<string[]>(window, "selectionOrder"));
                Invoke(window, "Fill", catalog, new string[0], path, false);
                Check(rows["Missing"].Cells[0].ReadOnly && rows["CycleB"].Cells[0].ReadOnly, "blocked checks");
                grid.CurrentCell = rows["Missing"].Cells[2];
                Check(line.Text.Contains("Gone (missing)"), "missing line " + line.Text);
                grid.CurrentCell = rows["Addon"].Cells[0];
                rows["Addon"].Cells[0].Value = true;
                Check(order() == "Library,Middle,Addon" && line.Text.Contains("Middle (checked)"), "chain " + order() + line.Text);
                var search = Field<TextBox>(window, "search");
                var selected = Field<CheckBox>(window, "selectedOnly");
                search.Text = "AdDoN";
                Check(rows["Addon"].Visible && !rows["Library"].Visible, "case insensitive search");
                search.Text = "no such mod";
                Check(grid.CurrentRow == null && order() == "Library,Middle,Addon", "empty filter lost selection");
                selected.Checked = true;
                search.Clear();
                Check(!rows["Other"].Visible && rows["Library"].Visible, "filter by selection");
                grid.CurrentCell = rows["Addon"].Cells[0];
                rows["Addon"].Cells[0].Value = false;
                Check(!rows["Addon"].Visible && order() == "Library,Middle", "remove visible selection");
                selected.Checked = false;
                rows["Addon"].Cells[0].Value = true;
                rows["Other"].Cells[0].Value = true;
                rows["Library"].Cells[0].Value = false;
                Check((bool)rows["Library"].Cells[0].Value, "required checkbox");
                rows["Third"].Cells[0].Value = true;
                Invoke(window, "SortSelection");
                Check(order() == "Library,Middle,Third,Other,Addon", "sorted " + order());
                Check((int)rows["Addon"].Cells[1].Value == 5 && rows["Addon"].Index == 4, "visible order");
                Check(!(bool)rows["Optional"].Cells[0].Value, "optional dependency activated");
                var saved = Field<string[]>(window, "selectionOrder");
                Check(catalog.Resolve(saved, WorkshopMod.CanTryRuntime, true).Select(m => m.Id).SequenceEqual(saved), "runtime order");
                Invoke(window, "Fill", catalog, saved, path, false);
                Check(order() == string.Join(",", saved), "refresh order");
                rows["Addon"].Cells[0].Value = false;
                rows["Middle"].Cells[0].Value = false;
                rows["Library"].Cells[0].Value = false;
                Check((bool)rows["Library"].Cells[0].Value && !(bool)rows["Middle"].Cells[0].Value, "shared library");
                Invoke(window, "Fill", catalog, new[] {"Addon", "Missing"}, path, false);
                Check(order() == "Library,Middle,Addon", "old selection");
                CheckReports(window, path);
            }
            var conflicts = new List<string>();
            var hard = ModOrder.Sort(catalog, new[] { "Conflict" }, conflicts);
            Check(string.Join(",", hard) == "Library,Conflict" && conflicts.Count == 1, "hint cycle");
            mods["Addon"].Requires = new[] { "FadedJavaLoaderBridge", "ZombieBuddy", "Library" };
            mods["Addon"].Status = "Legacy Java candidate";
            mods["Addon"].FjlJavaArchives = new[] { "embedded.jar" };
            Check(string.Join(",", ModOrder.Sort(catalog, new[] { "Addon" }, conflicts)) == "Library,Addon", "embedded loaders");
            Console.WriteLine("Passed selection, labels, refresh, shared dependencies, hints, conflicts and embedded providers.");
            if (args.Length < 3) return;
            var live = Catalog.Scan("42.23.0", args[1], new[] { args[2] }, args.Skip(3));
            var ids = live.Mods.Where(m => m.RuntimeBlocker == null && WorkshopMod.CanTryRuntime(m)).Select(m => m.Id).ToArray();
            conflicts.Clear();
            var sorted = ModOrder.Sort(live, ids, conflicts);
            Check(sorted.Length == ids.Length && sorted.SequenceEqual(ModOrder.Sort(live, sorted, new List<string>())), "stable repeated sort");
            var timer = Stopwatch.StartNew();
            const int iterations = 1000;
            for (int i = 0; i < iterations; ++i)
                ModOrder.Sort(live, ids, new List<string>());
            timer.Stop();
            Console.WriteLine("{0} scanned, {1} eligible, {2} conflicts. {3} sorts in {4:F2} ms, mean {5:F3} ms.",
                live.Mods.Count, ids.Length, conflicts.Count, iterations, timer.Elapsed.TotalMilliseconds, timer.Elapsed.TotalMilliseconds / iterations);
            foreach (string conflict in conflicts) Console.WriteLine(conflict);
        }
    }
}
