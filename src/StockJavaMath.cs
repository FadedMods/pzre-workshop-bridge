using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;

namespace PzreWorkshopBridge
{
    internal static class StockJavaMath
    {
        internal static string Prepare(string runtimeFolder, Catalog catalog)
        {
            foreach (string folder in catalog.StockFolders())
            {
                string source = Path.Combine(folder, "projectzomboid.jar");
                if (!File.Exists(source))
                    continue;
                try
                {
                    using (var input = ZipFile.OpenRead(source))
                    using (var buffer = new MemoryStream())
                    {
                        if (input.GetEntry("org/joml/Vector3fc.class") == null &&
                            input.GetEntry("org/lwjgl/util/vector/Matrix4f.class") == null)
                            continue;
                        using (var output = new ZipArchive(buffer, ZipArchiveMode.Create, true))
                        {
                            foreach (var item in input.Entries.Where(item => IsMathClass(item.FullName)))
                            {
                                var copy = output.CreateEntry(item.FullName, CompressionLevel.Fastest);
                                copy.LastWriteTime = item.LastWriteTime;
                                using (var read = item.Open())
                                using (var write = copy.Open())
                                    read.CopyTo(write);
                            }
                            foreach (string licenseName in new[] { "JOML.txt", "lwjgl2.txt" })
                            {
                                string notice = Path.Combine(folder, "license", licenseName);
                                if (File.Exists(notice))
                                    output.CreateEntryFromFile(notice, "META-INF/" + licenseName, CompressionLevel.Fastest);
                            }
                        }
                        byte[] jar = buffer.ToArray();
                        string fingerprint;
                        using (var sha = SHA256.Create())
                            fingerprint = BitConverter.ToString(sha.ComputeHash(jar)).Replace("-", "");
                        string name = "math-" + fingerprint + ".jar";
                        string path = Path.Combine(runtimeFolder, name);
                        if (!File.Exists(path))
                            ForkInstall.WriteAtomic(path, jar);
                        return name;
                    }
                }
                catch (InvalidDataException) { }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }
            return null;
        }

        private static bool IsMathClass(string name)
        {
            return name.EndsWith(".class", StringComparison.Ordinal) &&
                (name.StartsWith("org/joml/", StringComparison.Ordinal) ||
                 name.StartsWith("org/lwjgl/util/vector/", StringComparison.Ordinal));
        }
    }
}
