using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

namespace PzreWorkshopBridge
{
    internal sealed class AppliedProfile
    {
        public int SchemaVersion { get; set; }
        public string BaseHash { get; set; }
        public string PreviousHash { get; set; }
        public string AppliedHash { get; set; }
        public string StockVersion { get; set; }
        public string[] SelectedIds { get; set; }
        public string[] ResolvedIds { get; set; }
    }

    internal sealed class ForkInstall
    {
        internal const string AppName = "PZ: RE Workshop Bridge";
        internal const string ExeName = "PZRE-Workshop-Bridge.exe";
        internal const string DefaultStockVersion = "42.23.0";
        internal const string SupportedHash = "261865d222b335459b06de4996a4a4bfbf0259c26c9a5f101f738a1b961e8a2a";
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);
        private readonly string root;
        private readonly string executable;
        private readonly string itemFile;
        private readonly string bridgeFolder;
        private readonly string profileFile;
        private readonly string backupFile;

        internal string Folder { get { return root; } }

        internal ForkInstall(string directory)
        {
            if (string.IsNullOrWhiteSpace(directory))
                throw new ArgumentException("Choose the PZ: RE folder that contains pz.exe.");
            root = Path.GetFullPath(directory);
            if (!IsFork(root))
                throw new ArgumentException("Choose the PZ: RE folder that contains pz.exe and the pzre folder.");
            executable = Path.Combine(root, "pz.exe");
            itemFile = Path.Combine(root, "data", "items", "items.txt");
            bridgeFolder = Path.Combine(root, "workshop-bridge");
            profileFile = Path.Combine(bridgeFolder, "profile.json");
            backupFile = Path.Combine(bridgeFolder, "items.original.txt");
        }

        private static bool IsFork(string path)
        {
            return File.Exists(Path.Combine(path, "pz.exe")) && Directory.Exists(Path.Combine(path, "pzre"));
        }

        internal static string Find()
        {
            var found = new List<string>();
            foreach (string origin in new[] { AppDomain.CurrentDomain.BaseDirectory, Environment.CurrentDirectory })
            {
                try
                {
                    var directory = new DirectoryInfo(origin);
                    for (int i = 0; i < 4 && directory != null; i++, directory = directory.Parent)
                        ConsiderFork(directory.FullName, found);
                }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                catch (ArgumentException) { }
            }

            foreach (DriveInfo drive in DriveInfo.GetDrives())
            {
                if (drive.DriveType != DriveType.Fixed || !DriveReady(drive))
                    continue;
                foreach (string name in new[] { "PZRE", "PZ-RE", "PZ RE" })
                {
                    string directory = Path.Combine(drive.RootDirectory.FullName, name);
                    try
                    {
                        ConsiderFork(directory, found);
                        if (!Directory.Exists(directory))
                            continue;
                        foreach (string child in Directory.GetDirectories(directory))
                            ConsiderFork(child, found);
                    }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
            return found.Count == 0 ? "" : found
                .OrderByDescending(path => File.GetLastWriteTimeUtc(Path.Combine(path, "pz.exe")))
                .First();
        }

        // Project Zomboid's own Zomboid\Lua folder (layout.ini, keys, mod options), searched in the order
        // LocalModFolders prefers: a "PZ User Data" cache folder on any fixed drive, then the default locations.
        internal static string UserLuaFolder()
        {
            var candidates = new List<string>();
            foreach (DriveInfo drive in DriveInfo.GetDrives())
            {
                if (drive.DriveType == DriveType.Fixed && DriveReady(drive))
                    candidates.Add(Path.Combine(drive.RootDirectory.FullName, "PZ User Data", "Zomboid", "Lua"));
            }
            candidates.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Zomboid", "Lua"));
            candidates.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "Zomboid", "Lua"));
            return candidates.FirstOrDefault(Directory.Exists) ?? "";
        }

        internal static string[] LocalModFolders()
        {
            var userFolders = new List<string>();
            ConsiderFolder(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Zomboid"), userFolders);
            ConsiderFolder(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "Zomboid"), userFolders);
            foreach (DriveInfo drive in DriveInfo.GetDrives())
            {
                if (drive.DriveType != DriveType.Fixed || !DriveReady(drive))
                    continue;
                ConsiderFolder(Path.Combine(drive.RootDirectory.FullName, "PZ User Data", "Zomboid"), userFolders);
            }
            var found = new List<string>();
            var drafts = new List<string>();
            foreach (string folder in userFolders)
            {
                ConsiderFolder(Path.Combine(folder, "mods"), found);
                string workshop = Path.Combine(folder, "Workshop");
                try
                {
                    if (Directory.Exists(workshop))
                        foreach (string project in Directory.EnumerateDirectories(workshop))
                            ConsiderFolder(Path.Combine(project, "Contents", "mods"), drafts);
                }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }

            var preferred = found.Where(path => path.IndexOf(@"\PZ User Data\", StringComparison.OrdinalIgnoreCase) >= 0).ToList();
            if (preferred.Count == 0)
                return found.Concat(drafts).ToArray();
            var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string root in preferred)
            {
                try
                {
                    foreach (string child in Directory.GetDirectories(root))
                        names.Add(Path.GetFileName(child));
                }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }
            var kept = new List<string>();
            foreach (string root in found)
            {
                if (preferred.Contains(root, StringComparer.OrdinalIgnoreCase))
                {
                    kept.Add(root);
                    continue;
                }
                if (HasExtraChild(root, names))
                    kept.Add(root);
            }
            return kept.Concat(drafts).ToArray();
        }

        private static bool HasExtraChild(string root, HashSet<string> names)
        {
            try
            {
                foreach (string child in Directory.GetDirectories(root))
                    if (!names.Contains(Path.GetFileName(child)))
                        return true;
                return false;
            }
            catch (IOException) { return true; }
            catch (UnauthorizedAccessException) { return true; }
        }

        private static bool DriveReady(DriveInfo drive)
        {
            try { return drive.IsReady; }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        private static void ConsiderFork(string path, List<string> found)
        {
            try
            {
                if (string.IsNullOrWhiteSpace(path) || !IsFork(path))
                    return;
                string full = Path.GetFullPath(path);
                if (!found.Contains(full, StringComparer.OrdinalIgnoreCase))
                    found.Add(full);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            catch (ArgumentException) { }
        }

        private static void ConsiderFolder(string path, List<string> found)
        {
            try
            {
                if (string.IsNullOrWhiteSpace(path) || !Directory.Exists(path))
                    return;
                string full = Canonical(path);
                if (!found.Contains(full, StringComparer.OrdinalIgnoreCase))
                    found.Add(full);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            catch (ArgumentException) { }
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr CreateFileW(string path, int access, int share, IntPtr security, int disposition, int flags, IntPtr template);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern int GetFinalPathNameByHandleW(IntPtr handle, StringBuilder output, int capacity, int flags);

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool CloseHandle(IntPtr handle);

        private static string Canonical(string path)
        {
            const int FILE_FLAG_BACKUP_SEMANTICS = 0x02000000;
            IntPtr handle = CreateFileW(path, 0, 7, IntPtr.Zero, 3, FILE_FLAG_BACKUP_SEMANTICS, IntPtr.Zero);
            if (handle == new IntPtr(-1))
                return Path.GetFullPath(path);
            try
            {
                var buffer = new StringBuilder(1024);
                int length = GetFinalPathNameByHandleW(handle, buffer, buffer.Capacity, 0);
                if (length <= 0 || length >= buffer.Capacity)
                    return Path.GetFullPath(path);
                string final = buffer.ToString(0, length);
                if (final.StartsWith(@"\\?\", StringComparison.Ordinal))
                    final = final.Substring(4);
                return final;
            }
            finally
            {
                CloseHandle(handle);
            }
        }

        internal string Install()
        {
            string source = Assembly.GetExecutingAssembly().Location;
            string target = Path.Combine(root, ExeName);
            if (string.Equals(source, target, StringComparison.OrdinalIgnoreCase))
                return target;
            RejectLink(target);
            if (File.Exists(target) && FileVersionInfo.GetVersionInfo(target).ProductName != AppName)
                throw new IOException("An unrelated file already exists at " + target + ".");
            using (var input = File.OpenRead(source))
                WriteAtomic(target, input.CopyTo);
            return target;
        }

        internal AppliedProfile CurrentProfile()
        {
            var profile = ReadProfile();
            if (profile != null && File.Exists(itemFile) && HashFile(itemFile) == profile.AppliedHash)
                return profile;
            return null;
        }

        internal AppliedProfile Apply(Catalog catalog, string[] selectedIds)
        {
            var mods = catalog.Resolve(selectedIds);
            using (OpenLock())
            {
                EnsureIdle();
                if (HashFile(executable) != SupportedHash)
                    throw new InvalidOperationException("Item import supports PZ: RE commit 3813ee58b. This pz.exe is a different build.");
                if (!File.Exists(itemFile))
                    throw new FileNotFoundException("Run the PZ: RE installer to bake its item data first.", itemFile);
                byte[] current = File.ReadAllBytes(itemFile);
                string currentHash = Hash(current);
                var previous = ReadProfile();
                byte[] original = previous == null ? current : ReadBackup(previous, currentHash);

                if (previous == null && File.Exists(backupFile) && HashFile(backupFile) != currentHash)
                    throw new IOException("The previous item backup has no matching profile. Recover that backup before applying.");

                byte[] patched = ItemData.Apply(original, mods);
                var profile = new AppliedProfile {
                    SchemaVersion = 1,
                    BaseHash = Hash(original),
                    PreviousHash = currentHash,
                    AppliedHash = Hash(patched),
                    StockVersion = catalog.StockVersion,
                    SelectedIds = selectedIds,
                    ResolvedIds = mods.Select(mod => mod.Id).ToArray()
                };

                if (!File.Exists(backupFile))
                    WriteAtomic(backupFile, original);
                // Journal before replacement so a retry can identify both possible item file versions.
                WriteAtomic(profileFile, Utf8.GetBytes(Json(profile)));
                CheckCurrent(currentHash);
                if (profile.AppliedHash != currentHash)
                    WriteAtomic(itemFile, patched);
                return profile;
            }
        }

        internal bool Restore()
        {
            if (!Directory.Exists(bridgeFolder))
                return false;
            using (OpenLock())
            {
                EnsureIdle();
                var profile = ReadProfile();
                if (profile == null)
                    return false;
                string currentHash = HashFile(itemFile);
                byte[] original = ReadBackup(profile, currentHash);
                CheckCurrent(currentHash);
                if (currentHash != profile.BaseHash)
                    WriteAtomic(itemFile, original);
                File.Delete(profileFile);
                File.Delete(backupFile);
                return true;
            }
        }

        internal void Launch()
        {
            using (OpenLock())
            {
                var profile = ReadProfile();
                if (profile != null && HashFile(itemFile) != profile.AppliedHash)
                    throw new IOException("The item file has changed since Apply. Reapply the selection or restore the original before launching.");
                using (var process = Process.Start(new ProcessStartInfo(executable) { WorkingDirectory = root })) { }
            }
        }

        private AppliedProfile ReadProfile()
        {
            RejectLink(bridgeFolder);
            RejectLink(profileFile);
            if (!File.Exists(profileFile))
                return null;
            var profile = new JavaScriptSerializer().Deserialize<AppliedProfile>(File.ReadAllText(profileFile));
            if (profile == null || profile.SchemaVersion != 1 || profile.SelectedIds == null ||
                profile.ResolvedIds == null || profile.BaseHash == null ||
                profile.PreviousHash == null || profile.AppliedHash == null)
                throw new InvalidDataException("The Workshop Bridge profile is damaged.");
            return profile;
        }

        private byte[] ReadBackup(AppliedProfile profile, string currentHash)
        {
            if (currentHash != profile.BaseHash && currentHash != profile.PreviousHash && currentHash != profile.AppliedHash)
                throw new IOException("PZ: RE item data changed outside the bridge. The original backup is in " + backupFile + ".");
            byte[] original = File.ReadAllBytes(backupFile);
            if (Hash(original) != profile.BaseHash)
                throw new IOException("The original item backup no longer matches the profile.");
            return original;
        }

        private void CheckCurrent(string expected)
        {
            if (HashFile(itemFile) != expected)
                throw new IOException("The item file changed during this operation. Check the fork and try again.");
        }

        private FileStream OpenLock()
        {
            RejectLink(Path.Combine(root, "data"));
            RejectLink(Path.GetDirectoryName(itemFile));
            RejectLink(itemFile);
            RejectLink(bridgeFolder);
            RejectLink(backupFile);
            RejectLink(profileFile);
            Directory.CreateDirectory(bridgeFolder);
            string lockFile = Path.Combine(bridgeFolder, "bridge.lock");
            RejectLink(lockFile);
            return new FileStream(lockFile, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        }

        private static void RejectLink(string path)
        {
            if ((File.Exists(path) || Directory.Exists(path)) && (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Bridge-managed path is a link: " + path);
        }

        private static void EnsureIdle()
        {
            foreach (string name in new[] { "pz", "pzrbak", "pzre_installer" })
            {
                var processes = Process.GetProcessesByName(name);
                foreach (var process in processes)
                    process.Dispose();
                if (processes.Length > 0)
                    throw new InvalidOperationException("Close PZ: RE and its installer before changing item data.");
            }
        }

        internal static void WriteAtomic(string path, byte[] content)
        {
            WriteAtomic(path, file => file.Write(content, 0, content.Length));
        }

        internal static void WriteAtomic(string path, Action<Stream> write)
        {
            string temporary = FileSystemPath(Path.Combine(Path.GetDirectoryName(path), "." + Guid.NewGuid().ToString("N") + ".tmp"));
            path = FileSystemPath(path);
            try
            {
                using (var file = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    write(file);
                    file.Flush(true);
                }
                if (File.Exists(path))
                    File.Replace(temporary, path, null);
                else
                    File.Move(temporary, path);
            }
            finally
            {
                if (File.Exists(temporary))
                    File.Delete(temporary);
            }
        }

        internal static string FileSystemPath(string path, bool extended = false)
        {
            if ((!extended && path.Length < 248) || path.StartsWith(@"\\?\", StringComparison.Ordinal))
                return path;
            string full = Path.GetFullPath(path);
            return full.StartsWith(@"\\", StringComparison.Ordinal) ? @"\\?\UNC\" + full.Substring(2) : @"\\?\" + full;
        }

        internal static string Json(object value)
        {
            return new JavaScriptSerializer { MaxJsonLength = 16 * 1024 * 1024 }.Serialize(value);
        }

        internal static string HashFile(string path)
        {
            using (var file = File.OpenRead(path))
                return Hash(file);
        }

        internal static string Hash(Stream content)
        {
            using (var sha = SHA256.Create())
                return Hex(sha.ComputeHash(content));
        }

        internal static string Hash(byte[] content)
        {
            using (var sha = SHA256.Create())
                return Hex(sha.ComputeHash(content));
        }

        private static string Hex(byte[] bytes)
        {
            return BitConverter.ToString(bytes).Replace("-", "").ToLowerInvariant();
        }
    }
}
