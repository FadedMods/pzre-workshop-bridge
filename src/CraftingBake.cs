using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;

namespace PzreWorkshopBridge
{
    internal static class CraftingBake
    {
        private const string ScriptPrefix = @"scripts\";
        private const string GeneratedScriptPrefix = @"scripts\generated\";
        private static readonly string[] InputFolders = {
            @"scripts", @"lua\shared\Translate\EN", @"lua\server\CraftRecipeCode", @"lua\shared\Moveables"
        };

        private static readonly string[] Outputs = {
            "actions.txt", "entities.txt", "evolved.txt", "fixing.txt", "recipes.txt", "scrap.txt"
        };

        internal static bool IsInput(string path)
        {
            return InputFolders.Any(folder => path.StartsWith(@"media\" + folder + "\\", StringComparison.OrdinalIgnoreCase));
        }

        internal static string[] Prepare(string fork, string runtime, Catalog catalog,
            IEnumerable<WorkshopMod> mods, Dictionary<string, string> aliases, out string message)
        {
            var sources = mods.SelectMany(mod => mod.CraftingSources).ToArray();
            message = null;
            if (sources.Length == 0)
                return new string[0];
            string baker = Path.Combine(fork, "pzrbak.exe");
            string stock = catalog.StockFolders().Select(folder => Path.Combine(folder, "media"))
                .FirstOrDefault(folder => Directory.Exists(Path.Combine(folder, "scripts")));
            if (!File.Exists(baker) || stock == null)
            {
                message = "Crafting conversion needs the fork's pzrbak.exe and the local Steam Project Zomboid installation.";
                return new string[0];
            }

            string layout = Path.Combine(runtime, "layout.txt");
            string profile = File.Exists(layout) ? File.ReadAllText(layout).Trim() : "";
            bool generatedModScripts = (profile == "5ac21e1a8" || profile == "f95f254a1") &&
                Directory.Exists(Path.Combine(stock, GeneratedScriptPrefix));
            string key = Fingerprint(stock, sources, aliases, baker, generatedModScripts);
            string result = Path.Combine(runtime, "baked", key);
            string savedRows = Path.Combine(result, "rows.txt");
            if (File.Exists(savedRows))
            {
                string[] cached = File.ReadAllLines(savedRows).Where(row => row.Length > 0).ToArray();
                if (cached.All(row => RowReady(fork, row)))
                {
                    message = cached.Length == 0
                        ? "Crafting files matched the stock game. Using the saved check."
                        : "Reused " + cached.Length + " baked crafting tables.";
                    return cached;
                }
            }
            // Keep staging on the fork's volume and avoid an extra directory in each input path.
            string stageId = Guid.NewGuid().ToString("N").Substring(0, 8);
            string stage = Path.Combine(fork, ".pzb-" + stageId);
            string media = Path.Combine(stage, "media");
            string baseline = Path.Combine(stage, "baseline");
            string modified = Path.Combine(stage, "modified");
            string log = Path.Combine(result, "bake.log");
            try
            {
                Directory.CreateDirectory(result);
                Directory.CreateDirectory(media);
                foreach (string folder in InputFolders)
                {
                    string path = Path.Combine(stock, folder);
                    if (!Directory.Exists(path))
                        continue;
                    foreach (string source in Directory.EnumerateFiles(path, "*", SearchOption.AllDirectories))
                        Copy(source, Path.Combine(media, source.Substring(stock.Length + 1)));
                }
                Bake(baker, fork, media, baseline, log, "-domain:crafting", 120000);
                // This baker reads recipes below scripts/generated. Keep a separate subtree so loose
                // mod scripts cannot overwrite generated stock files with the same relative name.
                string looseScripts = generatedModScripts
                    ? Path.Combine(GeneratedScriptPrefix, "workshop-" + stageId) : null;
                foreach (var source in sources)
                {
                    string path = source.Key.Substring(@"media\".Length);
                    string destination = Path.Combine(media, BakerInputPath(path, looseScripts));
                    Copy(source.Value, destination);
                    if (path.StartsWith(ScriptPrefix, StringComparison.OrdinalIgnoreCase))
                        ItemBake.RewriteAliases(destination, aliases);
                }
                Bake(baker, fork, media, modified, log, "-domain:crafting", 120000);

                var rows = new List<string>();
                string assets = Path.Combine(result, "crafting");
                foreach (string name in Outputs)
                {
                    byte[] original = File.ReadAllBytes(Path.Combine(baseline, "crafting", name));
                    byte[] output = File.ReadAllBytes(Path.Combine(modified, "crafting", name));
                    if (original.SequenceEqual(output))
                        continue;
                    Directory.CreateDirectory(assets);
                    ForkInstall.WriteAtomic(Path.Combine(assets, name), output);
                    rows.Add("asset\tdata/crafting/" + name + "\tworkshop-bridge/runtime/baked/" + key + "/crafting/" + name);
                }
                message = "The fork's baker produced " + rows.Count + " changed crafting tables.";
                ForkInstall.WriteAtomic(savedRows, Encoding.UTF8.GetBytes(string.Join("\r\n", rows.ToArray()) + "\r\n"));
                return rows.ToArray();
            }
            catch (Exception error)
            {
                if (!(error is IOException || error is UnauthorizedAccessException ||
                    error is System.ComponentModel.Win32Exception || error is TimeoutException))
                    throw;
                message = "Crafting conversion failed. " + error.Message + " Bake log " + log;
                return new string[0];
            }
            finally
            {
                string stagingPath = ForkInstall.FileSystemPath(stage, true);
                if (Directory.Exists(stagingPath))
                {
                    try { Directory.Delete(stagingPath, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        internal static string BakerInputPath(string path, string looseScripts)
        {
            if (looseScripts == null || !path.StartsWith(ScriptPrefix, StringComparison.OrdinalIgnoreCase) ||
                path.StartsWith(GeneratedScriptPrefix, StringComparison.OrdinalIgnoreCase))
                return path;
            return Path.Combine(looseScripts, path.Substring(ScriptPrefix.Length));
        }

        private static bool RowReady(string fork, string row)
        {
            string[] parts = row.Split('\t');
            return parts.Length >= 3 && parts[0] == "asset" &&
                File.Exists(Path.Combine(fork, parts[2].Replace('/', '\\')));
        }

        private static string Fingerprint(string stock, KeyValuePair<string, string>[] sources,
            Dictionary<string, string> aliases, string baker, bool generatedModScripts)
        {
            using (var sha = SHA256.Create())
            using (var stream = new CryptoStream(Stream.Null, sha, CryptoStreamMode.Write))
            using (var writer = new BinaryWriter(stream, Encoding.UTF8, true))
            {
                writer.Write(generatedModScripts ? "PZRE-craft-2" : "PZRE-craft-1");
                var bakerInfo = new FileInfo(baker);
                writer.Write(bakerInfo.Length);
                writer.Write(bakerInfo.LastWriteTimeUtc.Ticks);
                foreach (string folder in InputFolders)
                {
                    string path = Path.Combine(stock, folder);
                    if (!Directory.Exists(path))
                        continue;
                    foreach (string file in Directory.EnumerateFiles(path, "*", SearchOption.AllDirectories)
                        .OrderBy(item => item, StringComparer.OrdinalIgnoreCase))
                    {
                        var info = new FileInfo(file);
                        writer.Write(file.Substring(stock.Length));
                        writer.Write(info.Length);
                        writer.Write(info.LastWriteTimeUtc.Ticks);
                    }
                }
                foreach (var source in sources.OrderBy(item => item.Key, StringComparer.OrdinalIgnoreCase))
                {
                    var info = new FileInfo(source.Value);
                    writer.Write(source.Key);
                    writer.Write(info.Length);
                    writer.Write(info.LastWriteTimeUtc.Ticks);
                }
                if (aliases != null)
                    foreach (var alias in aliases.OrderBy(item => item.Key, StringComparer.Ordinal))
                    {
                        writer.Write(alias.Key);
                        writer.Write(alias.Value);
                    }
                writer.Flush();
                stream.FlushFinalBlock();
                return "craft-" + BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant();
            }
        }

        private static string Captured(StringBuilder text)
        {
            lock (text)
                return text.ToString();
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern bool CreateHardLinkW(string lpFileName, string lpExistingFileName, IntPtr lpSecurityAttributes);

        internal static void Copy(string source, string target)
        {
            Directory.CreateDirectory(ForkInstall.FileSystemPath(Path.GetDirectoryName(target)));
            File.Copy(ForkInstall.FileSystemPath(source), ForkInstall.FileSystemPath(target), true);
        }

        internal static void LinkOrCopy(string source, string target)
        {
            string dst = ForkInstall.FileSystemPath(target);
            string src = ForkInstall.FileSystemPath(source);
            Directory.CreateDirectory(ForkInstall.FileSystemPath(Path.GetDirectoryName(target)));
            if (File.Exists(dst))
                File.Delete(dst);
            if (!CreateHardLinkW(dst, src, IntPtr.Zero))
                File.Copy(src, dst, true);
        }

        internal static void Bake(string baker, string fork, string media, string output, string log,
            string domains, int timeout)
        {
            var start = new ProcessStartInfo(baker) {
                Arguments = "bake " + domains + " -progress:lines \"-media:" + media + "\" \"-out:" + output +
                    "\" \"-pzre:" + Path.Combine(fork, "pzre") + "\"",
                WorkingDirectory = Path.GetDirectoryName(log),
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8
            };
            RunAssetCompiler(start, log, timeout, "The fork's baker");
        }

        internal static void RunAssetCompiler(ProcessStartInfo start, string log, int timeout, string compiler)
        {
            var stdout = new StringBuilder();
            var errors = new StringBuilder();
            using (var process = new Process { StartInfo = start })
            {
                process.OutputDataReceived += (sender, args) =>
                {
                    if (args.Data != null)
                        lock (stdout)
                            stdout.AppendLine(args.Data);
                };
                process.ErrorDataReceived += (sender, args) =>
                {
                    if (args.Data != null)
                        lock (errors)
                            errors.AppendLine(args.Data);
                };
                process.Start();
                process.BeginOutputReadLine();
                process.BeginErrorReadLine();
                if (!process.WaitForExit(timeout))
                {
                    process.Kill();
                    process.WaitForExit();
                    File.AppendAllText(log, Captured(stdout) + Captured(errors));
                    throw new TimeoutException(compiler + " exceeded " + timeout / 1000 + " seconds.");
                }
                process.WaitForExit();
                File.AppendAllText(log, Captured(stdout) + Captured(errors));
                if (process.ExitCode != 0)
                    throw new IOException(compiler + " exited with status " + process.ExitCode + ".");
            }
        }
    }
}
