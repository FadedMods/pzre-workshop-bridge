using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

[assembly: AssemblyTitle("PZ: RE Workshop Bridge")]
[assembly: AssemblyProduct("PZ: RE Workshop Bridge")]
[assembly: AssemblyVersion("0.36.5.2")]
[assembly: AssemblyFileVersion("0.36.5.2")]

namespace PzreWorkshopBridge
{
    internal static class Program
    {
        [DllImport("kernel32.dll")]
        private static extern bool AttachConsole(uint processId);

        [DllImport("kernel32.dll")]
        private static extern IntPtr GetStdHandle(int standardHandle);

        [STAThread]
        private static int Main(string[] args)
        {
            AppContext.SetSwitch("Switch.System.IO.UseLegacyPathHandling", false);
            AppContext.SetSwitch("Switch.System.IO.BlockLongPaths", false);
            if (args.Length == 0)
            {
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new BridgeWindow());
                return 0;
            }
            if (GetStdHandle(-11) == IntPtr.Zero)
                AttachConsole(uint.MaxValue);
            if (Console.IsOutputRedirected)
                Console.SetOut(new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { AutoFlush = true });
            if (Console.IsErrorRedirected)
                Console.SetError(new StreamWriter(Console.OpenStandardError(), new UTF8Encoding(false)) { AutoFlush = true });
            try
            {
                Run(args);
                return 0;
            }
            catch (Exception error)
            {
                Console.Error.WriteLine(error.Message);
                return 1;
            }
        }

        private static void Run(string[] args)
        {
            if (args[0] == "--help" || args[0] == "help")
            {
                Console.WriteLine("scan [--version " + ForkInstall.DefaultStockVersion + "] [--steam PATH] [--workshop PATH] [--local PATH] [--json PATH]");
                Console.WriteLine("install | restore | launch [--fork PATH]");
                Console.WriteLine("apply --mods ID[,ID] [--fork PATH] [--version " + ForkInstall.DefaultStockVersion + "] [--steam PATH] [--workshop PATH] [--local PATH]");
                Console.WriteLine("runtime-install [--fork PATH]");
                Console.WriteLine("runtime-launch [--fork PATH] [--profiler on|off] [--debug on|off]");
                Console.WriteLine("runtime-config [--fork PATH] [--mods ID[,ID]] [--lua PATH] [--java JAR] [--java-home PATH] [--ui fork|mod] [--language EN|RU|PL|CN|DE|ES]");
                return;
            }

            var allowed = new Dictionary<string, string[]> {
                { "scan", new[] { "--version", "--steam", "--workshop", "--local", "--json" } },
                { "install", new[] { "--fork" } },
                { "restore", new[] { "--fork" } },
                { "launch", new[] { "--fork" } },
                { "apply", new[] { "--fork", "--version", "--steam", "--workshop", "--local", "--mods" } },
                { "runtime-install", new[] { "--fork" } },
                { "runtime-launch", new[] { "--fork", "--profiler", "--debug" } },
                { "runtime-config", new[] { "--fork", "--version", "--steam", "--workshop", "--local", "--mods",
                    "--lua", "--java", "--java-home", "--ui", "--language" } }
            };
            string[] flags;
            if (!allowed.TryGetValue(args[0], out flags))
                throw new ArgumentException("Unknown command. Run with --help for usage.");
            var options = new List<KeyValuePair<string, string>>();
            for (int i = 1; i < args.Length; i += 2)
            {
                if (!flags.Contains(args[i]) || i + 1 >= args.Length || args[i + 1].StartsWith("--", StringComparison.Ordinal))
                    throw new ArgumentException("Invalid option: " + args[i]);
                options.Add(new KeyValuePair<string, string>(args[i], args[i + 1]));
            }
            var values = options.ToLookup(option => option.Key, option => option.Value);
            string[] repeatable = { "--local", "--workshop", "--lua", "--java" };
            foreach (var option in values.Where(option => !repeatable.Contains(option.Key)))
                if (option.Count() > 1)
                    throw new ArgumentException("Duplicate option: " + option.Key);

            if (args[0] == "scan" || args[0] == "apply" || args[0] == "runtime-config")
            {
                var catalog = Catalog.Scan(values["--version"].FirstOrDefault() ?? ForkInstall.DefaultStockVersion,
                    values["--steam"].FirstOrDefault(), values["--workshop"], values["--local"]);
                if (args[0] == "scan")
                {
                    string report = values["--json"].FirstOrDefault();
                    if (report != null)
                        ForkInstall.WriteAtomic(Path.GetFullPath(report), Encoding.UTF8.GetBytes(ForkInstall.Json(catalog)));
                    foreach (var mod in catalog.Mods)
                        Console.WriteLine("{0}  {1}  {2}", mod.Id, mod.Status, mod.WorkshopId ?? "local");
                    foreach (string warning in catalog.Warnings)
                        Console.Error.WriteLine(warning);
                    Console.WriteLine("{0} mods across {1} Workshop roots.", catalog.Mods.Count, catalog.WorkshopRoots.Length);
                    return;
                }
                string selection = values["--mods"].FirstOrDefault();
                if (args[0] == "runtime-config")
                {
                    string[] selected = string.IsNullOrWhiteSpace(selection) ? new string[0] :
                        selection.Split(',').Select(id => id.Trim()).ToArray();
                    var installation = new ForkInstall(values["--fork"].FirstOrDefault() ?? ForkInstall.Find());
                    string ui = values["--ui"].FirstOrDefault() ?? "fork";
                    if (ui != "fork" && ui != "mod")
                        throw new ArgumentException("Use --ui fork or --ui mod.");
                    string bake = new ForkRuntime(installation).Configure(catalog, selected, values["--lua"], values["--java"],
                        values["--java-home"].FirstOrDefault(), ui == "mod", values["--language"].FirstOrDefault() ?? "EN");
                    Console.WriteLine("Saved the in-process runtime profile.");
                    if (bake != null)
                        Console.WriteLine(bake);
                    return;
                }
                if (string.IsNullOrWhiteSpace(selection))
                    throw new ArgumentException("Use --mods with a comma-separated list of mod IDs.");
                var ids = selection.Split(',').Select(id => id.Trim()).ToArray();
                var profile = new ForkInstall(values["--fork"].FirstOrDefault() ?? ForkInstall.Find()).Apply(catalog, ids);
                Console.WriteLine("Applied " + string.Join(", ", profile.ResolvedIds) + ".");
                return;
            }

            var fork = new ForkInstall(values["--fork"].FirstOrDefault() ?? ForkInstall.Find());
            switch (args[0])
            {
                case "install":
                    Console.WriteLine("Installed " + fork.Install());
                    break;
                case "restore":
                    Console.WriteLine(fork.Restore() ? "Restored original item data." : "No applied profile.");
                    break;
                case "launch":
                    fork.Launch();
                    Console.WriteLine("Started PZ: RE.");
                    break;
                case "runtime-install":
                    new ForkRuntime(fork).Install();
                    fork.Install();
                    Console.WriteLine("Installed pz-workshop.exe and its in-process runtime.");
                    break;
                case "runtime-launch":
                    var profiler = values["--profiler"].FirstOrDefault() ?? "off";
                    if (profiler != "on" && profiler != "off")
                        throw new ArgumentException("Use --profiler on or --profiler off.");
                    var debugOpt = values["--debug"].FirstOrDefault() ?? "off";
                    if (debugOpt != "on" && debugOpt != "off")
                        throw new ArgumentException("Use --debug on or --debug off.");
                    using (var process = new ForkRuntime(fork).Launch(profileMods: profiler == "on", devDebug: debugOpt == "on")) { }
                    Console.WriteLine("Started PZ: RE with the Workshop runtime.");
                    break;
            }
        }
    }
}
