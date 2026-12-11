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
            Directory.CreateDirectory(ForkInstall.FileSystemPath(destination));
            using (Lock(destination))
            {
                if (Complete(destination, files))
                    return;
                foreach (string file in files)
                {
                    string target = Path.Combine(destination, file);
                    Directory.CreateDirectory(ForkInstall.FileSystemPath(Path.GetDirectoryName(target)));
                    using (var source = File.OpenRead(ForkInstall.FileSystemPath(Path.Combine(output, file))))
                        ForkInstall.WriteAtomic(target, source.CopyTo);
                }
                ForkInstall.WriteAtomic(Path.Combine(destination, Ready), new byte[] { 1 });
            }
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
