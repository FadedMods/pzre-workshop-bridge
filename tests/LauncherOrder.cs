using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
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

        [STAThread]
        public static void Main(string[] args)
        {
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
