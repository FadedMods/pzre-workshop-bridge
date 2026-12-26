using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;

namespace PzreWorkshopBridge
{
    internal static class BakeCache
    {
        private const string Ready = ".ready";

        internal static string NativeInput(string fork, string name, IEnumerable<string> profile)
        {
            string key = "asset\tdata/" + name.Replace('\\', '/') + "\t";
            string row = profile.LastOrDefault(value => value.StartsWith(key, StringComparison.OrdinalIgnoreCase));
            return row == null ? Path.Combine(fork, "data", name) : Path.Combine(fork, row.Substring(key.Length));
        }

        internal static bool Complete(string directory, params string[] files)
        {
            return File.Exists(ForkInstall.FileSystemPath(Path.Combine(directory, Ready))) &&
                files.All(file => File.Exists(ForkInstall.FileSystemPath(Path.Combine(directory, file))));
        }

        internal static void Publish(string output, string destination, params string[] files)
        {
            PublishFiles(output, destination, files, false);
        }

        // Only for single-use generated files in a private staging directory.
        internal static void PublishStaged(string output, string destination, string[] files)
        {
            PublishFiles(output, destination, files, true);
        }

        private static void PublishFiles(string output, string destination, string[] files, bool consume)
        {
            Directory.CreateDirectory(ForkInstall.FileSystemPath(destination));
            using (Lock(destination))
            {
                if (Complete(destination, files))
                    return;
                foreach (string file in files)
                {
                    string target = Path.Combine(destination, file);
                    Directory.CreateDirectory(ForkInstall.FileSystemPath(Path.GetDirectoryName(target)));
                    string generated = ForkInstall.FileSystemPath(Path.Combine(output, file));
                    string finalPath = ForkInstall.FileSystemPath(target);
                    if (consume && !File.Exists(finalPath))
                    {
                        // Move only complete, closed outputs. Readers still require .ready.
                        try { File.Move(generated, finalPath); continue; }
                        catch (IOException) { /* Fall back to atomic copy on other volumes. */ }
                    }
                    using (var source = File.OpenRead(generated))
                        ForkInstall.WriteAtomic(target, source.CopyTo);
                }
                ForkInstall.WriteAtomic(Path.Combine(destination, Ready), new byte[] { 1 });
            }
            PruneOldSiblings(destination);
        }

        private static void PruneOldSiblings(string current)
        {
            try
            {
                string parent = Path.GetDirectoryName(current);
                if (string.IsNullOrEmpty(parent) || !Directory.Exists(parent)) return;
                string keepName = Path.GetFileName(current);
                int dash = keepName.IndexOf('-');
                if (dash <= 0) return;
                // Only prune older caches of the SAME bake category (e.g. "wardrobe-" only prunes
                // older "wardrobe-*" folders — never "maps", "items-*", "vehicles-*", "sound-*", etc.).
                string prefix = keepName.Substring(0, dash + 1);
                var siblings = Directory.GetDirectories(parent)
                    .Where(d =>
                    {
                        string name = Path.GetFileName(d);
                        return name.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) &&
                            !name.Equals(keepName, StringComparison.OrdinalIgnoreCase);
                    })
                    .OrderByDescending(d => Directory.GetLastWriteTimeUtc(d))
                    .Skip(1) // keep at most 1 previous cache of this same category
                    .ToList();
                foreach (string old in siblings)
                {
                    try { Directory.Delete(ForkInstall.FileSystemPath(old), true); }
                    catch { }
                }
            }
            catch { }
        }

        private static FileStream Lock(string directory)
        {
            string path = ForkInstall.FileSystemPath(Path.Combine(directory, ".publish.lock"));
            for (int retry = 0; ; ++retry)
            {
                try { return new FileStream(path, FileMode.OpenOrCreate, FileAccess.Write, FileShare.None); }
                catch (IOException error)
                {
                    int code = error.HResult & 0xffff;
                    if (retry >= 100 || (code != 32 && code != 33))
                        throw;
                    Thread.Sleep(50);
                }
            }
        }
    }
}
