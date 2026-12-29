using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    internal sealed class ModListEntry
    {
        internal string ModId;
        internal string WorkshopId;
        internal string Name;
    }

    internal sealed class ModPreset
    {
        internal string Name;
        internal string StockVersion;
        internal bool ReplaceForkUi;
        internal bool ClassicVanillaUi;
        internal List<ModListEntry> Mods = new List<ModListEntry>();
    }

    internal static class ModPresetStore
    {
        internal static string PresetsFolder()
        {
            string baseDir = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            string dir = Path.Combine(baseDir, "PZRE-Workshop-Bridge", "presets");
            Directory.CreateDirectory(dir);
            return dir;
        }

        private static string SafeFileName(string name)
        {
            foreach (char c in Path.GetInvalidFileNameChars())
                name = name.Replace(c, '_');
            return name.Trim();
        }

        internal static string[] ListPresets()
        {
            string dir = PresetsFolder();
            if (!Directory.Exists(dir)) return new string[0];
            return Directory.GetFiles(dir, "*.json")
                .Select(Path.GetFileNameWithoutExtension)
                .OrderBy(n => n, StringComparer.OrdinalIgnoreCase)
                .ToArray();
        }

        internal static void SavePreset(ModPreset preset)
        {
            string safe = SafeFileName(preset.Name);
            if (safe.Length == 0) throw new ArgumentException("Enter a preset name.");
            string path = Path.Combine(PresetsFolder(), safe + ".json");
            ExportToJson(path, preset);
        }

        internal static ModPreset LoadPreset(string name)
        {
            string path = Path.Combine(PresetsFolder(), SafeFileName(name) + ".json");
            return ImportFromFile(path);
        }

        internal static void DeletePreset(string name)
        {
            string path = Path.Combine(PresetsFolder(), SafeFileName(name) + ".json");
            if (File.Exists(path)) File.Delete(path);
        }

        internal static void ExportToFile(string path, ModPreset preset)
        {
            if (path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
                ExportToText(path, preset);
            else
                ExportToJson(path, preset);
        }

        private static string JsonEscape(string s)
        {
            if (string.IsNullOrEmpty(s)) return "";
            return s.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\r", "").Replace("\n", "\\n");
        }

        private static void ExportToJson(string path, ModPreset preset)
        {
            var sb = new StringBuilder();
            sb.AppendLine("{");
            sb.AppendLine("  \"format\": \"pzre-workshop-bridge-modlist\",");
            sb.AppendLine("  \"version\": 1,");
            sb.AppendLine("  \"name\": \"" + JsonEscape(preset.Name ?? "") + "\",");
            sb.AppendLine("  \"stockVersion\": \"" + JsonEscape(preset.StockVersion ?? ForkInstall.DefaultStockVersion) + "\",");
            sb.AppendLine("  \"replaceForkUi\": " + (preset.ReplaceForkUi ? "true" : "false") + ",");
            sb.AppendLine("  \"classicVanillaUi\": " + (preset.ClassicVanillaUi ? "true" : "false") + ",");
            sb.AppendLine("  \"exportedAt\": \"" + DateTime.UtcNow.ToString("o") + "\",");
            sb.AppendLine("  \"mods\": [");
            for (int i = 0; i < preset.Mods.Count; i++)
            {
                var m = preset.Mods[i];
                sb.Append("    { \"order\": " + (i + 1) + ", \"modId\": \"" + JsonEscape(m.ModId) +
                    "\", \"workshopId\": \"" + JsonEscape(m.WorkshopId ?? "") +
                    "\", \"name\": \"" + JsonEscape(m.Name ?? m.ModId) + "\" }");
                sb.AppendLine(i + 1 < preset.Mods.Count ? "," : "");
            }
            sb.AppendLine("  ]");
            sb.AppendLine("}");
            File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
        }

        private static void ExportToText(string path, ModPreset preset)
        {
            var lines = new List<string> {
                "# PZ:RE Workshop Bridge Mod List",
                "# Format: order<TAB>modId<TAB>workshopId<TAB>name",
                "# Name: " + (preset.Name ?? ""),
                "# StockVersion: " + (preset.StockVersion ?? ForkInstall.DefaultStockVersion),
                "# ReplaceForkUi: " + (preset.ReplaceForkUi ? "true" : "false"),
                "# ClassicVanillaUi: " + (preset.ClassicVanillaUi ? "true" : "false")
            };
            for (int i = 0; i < preset.Mods.Count; i++)
            {
                var m = preset.Mods[i];
                lines.Add((i + 1) + "\t" + m.ModId + "\t" + (m.WorkshopId ?? "") + "\t" + (m.Name ?? m.ModId));
            }
            File.WriteAllLines(path, lines, new UTF8Encoding(false));
        }

        internal static ModPreset ImportFromFile(string path)
        {
            string content = File.ReadAllText(path, Encoding.UTF8);
            string trimmed = content.TrimStart();
            if (trimmed.StartsWith("{", StringComparison.Ordinal))
                return ParseJson(content, Path.GetFileNameWithoutExtension(path));
            return ParseText(content, Path.GetFileNameWithoutExtension(path));
        }

        private static ModPreset ParseJson(string json, string fallbackName)
        {
            var preset = new ModPreset { Name = fallbackName };
            var nameMatch = Regex.Match(json, @"""name""\s*:\s*""((?:\\.|[^""])*)""");
            if (nameMatch.Success && nameMatch.Groups[1].Value.Length > 0)
                preset.Name = UnescapeJson(nameMatch.Groups[1].Value);
            var svMatch = Regex.Match(json, @"""stockVersion""\s*:\s*""((?:\\.|[^""])*)""");
            if (svMatch.Success) preset.StockVersion = UnescapeJson(svMatch.Groups[1].Value);
            var uiMatch = Regex.Match(json, @"""replaceForkUi""\s*:\s*(true|false)", RegexOptions.IgnoreCase);
            if (uiMatch.Success) preset.ReplaceForkUi = uiMatch.Groups[1].Value.Equals("true", StringComparison.OrdinalIgnoreCase);
            var classicMatch = Regex.Match(json, @"""classicVanillaUi""\s*:\s*(true|false)", RegexOptions.IgnoreCase);
            if (classicMatch.Success) preset.ClassicVanillaUi = classicMatch.Groups[1].Value.Equals("true", StringComparison.OrdinalIgnoreCase);

            var modObjects = Regex.Matches(json, @"\{[^{}]*""modId""\s*:\s*""((?:\\.|[^""])*)""[^{}]*\}");
            foreach (Match m in modObjects)
            {
                string block = m.Value;
                string id = UnescapeJson(m.Groups[1].Value).Trim();
                if (id.Length == 0) continue;
                var ws = Regex.Match(block, @"""workshopId""\s*:\s*""((?:\\.|[^""])*)""");
                var nm = Regex.Match(block, @"""name""\s*:\s*""((?:\\.|[^""])*)""");
                preset.Mods.Add(new ModListEntry {
                    ModId = id,
                    WorkshopId = ws.Success ? UnescapeJson(ws.Groups[1].Value).Trim() : "",
                    Name = nm.Success ? UnescapeJson(nm.Groups[1].Value).Trim() : id
                });
            }
            return preset;
        }

        private static ModPreset ParseText(string text, string fallbackName)
        {
            var preset = new ModPreset { Name = fallbackName };
            foreach (string raw in text.Split(new[] { "\r\n", "\n" }, StringSplitOptions.None))
            {
                string line = raw.Trim();
                if (line.Length == 0) continue;
                if (line.StartsWith("#", StringComparison.Ordinal))
                {
                    if (line.StartsWith("# ReplaceForkUi:", StringComparison.OrdinalIgnoreCase))
                        preset.ReplaceForkUi = line.IndexOf("true", StringComparison.OrdinalIgnoreCase) >= 0;
                    if (line.StartsWith("# ClassicVanillaUi:", StringComparison.OrdinalIgnoreCase))
                        preset.ClassicVanillaUi = line.IndexOf("true", StringComparison.OrdinalIgnoreCase) >= 0;
                    continue;
                }
                string[] tabs = line.Split('\t');
                if (tabs.Length >= 2)
                {
                    int dummy;
                    int offset = int.TryParse(tabs[0].Trim(), out dummy) ? 1 : 0;
                    string id = tabs[offset].Trim();
                    string ws = tabs.Length > offset + 1 ? tabs[offset + 1].Trim() : "";
                    string nm = tabs.Length > offset + 2 ? tabs[offset + 2].Trim() : id;
                    if (id.Length > 0)
                        preset.Mods.Add(new ModListEntry { ModId = id, WorkshopId = ws, Name = nm });
                    continue;
                }
                // Also accept "ModId [WorkshopId]" or plain "ModId"
                var bracket = Regex.Match(line, @"^(?:\d+\.\s*)?([^\[\]]+?)\s*(?:\[([^\]]+)\])?$");
                if (bracket.Success)
                {
                    string id = bracket.Groups[1].Value.Trim();
                    string ws = bracket.Groups[2].Success ? bracket.Groups[2].Value.Trim() : "";
                    if (id.Length > 0)
                        preset.Mods.Add(new ModListEntry { ModId = id, WorkshopId = ws, Name = id });
                }
            }
            return preset;
        }

        private static string UnescapeJson(string s)
        {
            return s.Replace("\\n", "\n").Replace("\\\"", "\"").Replace("\\\\", "\\");
        }
    }

    internal sealed class ModImportDialog : Form
    {
        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        private static readonly Color Ink = Color.FromArgb(11, 12, 14);
        private static readonly Color PanelBg = Color.FromArgb(19, 21, 26);
        private static readonly Color FieldBg = Color.FromArgb(15, 17, 22);
        private static readonly Color Line = Color.FromArgb(39, 44, 54);
        private static readonly Color Edge = Color.FromArgb(61, 69, 84);
        private static readonly Color Paper = Color.FromArgb(242, 239, 233);
        private static readonly Color Muted = Color.FromArgb(157, 165, 178);
        private static readonly Color Accent = Color.FromArgb(200, 35, 44);
        private static readonly Color AccentBright = Color.FromArgb(224, 50, 59);
        private static readonly Color Warning = Color.FromArgb(232, 168, 73);
        private static readonly Color Raised = Color.FromArgb(28, 32, 40);

        internal bool MergeSelection { get; private set; }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try { int dark = 1; DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int)); } catch { }
        }

        internal ModImportDialog(string sourceName, int totalCount, List<string> matchedIds,
            List<ModListEntry> missingMods, List<string> unresolvedDeps, Icon icon)
        {
            Text = "PZ: RE — Import Mod List";
            Icon = icon;
            AutoScaleMode = AutoScaleMode.Dpi;
            StartPosition = FormStartPosition.CenterParent;
            MinimumSize = new Size(640, 440);
            ClientSize = new Size(720, 500);
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Ink;
            ForeColor = Paper;

            var header = new Panel { Dock = DockStyle.Top, Height = 64, BackColor = PanelBg, Padding = new Padding(16, 12, 16, 10) };
            header.Controls.Add(new Label {
                Text = "IMPORT MOD LIST", AutoSize = true, Location = new Point(16, 12),
                Font = new Font("Segoe UI", 13f, FontStyle.Bold), ForeColor = Paper
            });
            header.Controls.Add(new Label {
                Text = sourceName + "   ·   " + BridgeText.F("{0} of {1} mods installed", matchedIds.Count, totalCount) +
                    (missingMods.Count > 0 ? "   ·   " + BridgeText.F("{0} missing", missingMods.Count) : "") +
                    (unresolvedDeps.Count > 0 ? "   ·   " + BridgeText.F("{0} unresolved dependencies", unresolvedDeps.Count) : ""),
                AutoSize = true, Location = new Point(17, 38),
                ForeColor = (missingMods.Count > 0 || unresolvedDeps.Count > 0) ? Warning : Muted
            });
            var divider = new Panel { Dock = DockStyle.Top, Height = 2, BackColor = Accent };

            var report = new TextBox {
                Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical,
                BackColor = FieldBg, ForeColor = Paper, BorderStyle = BorderStyle.None,
                Font = new Font("Consolas", 9.2f)
            };
            var sb = new StringBuilder();
            if (missingMods.Count > 0)
            {
                sb.AppendLine("=== " + BridgeText.F("MISSING MODS ({0}) — subscribe on Steam Workshop", missingMods.Count) + " ===");
                foreach (var m in missingMods)
                    sb.AppendLine("  - " + m.Name + "  [" + m.ModId + (string.IsNullOrEmpty(m.WorkshopId) ? "" : " | Workshop " + m.WorkshopId) + "]");
                sb.AppendLine();
            }
            if (unresolvedDeps.Count > 0)
            {
                sb.AppendLine("=== " + BridgeText.F("UNRESOLVED DEPENDENCIES ({0})", unresolvedDeps.Count) + " ===");
                foreach (string dep in unresolvedDeps)
                    sb.AppendLine("  - " + dep);
                sb.AppendLine();
            }
            sb.AppendLine("=== " + BridgeText.F("MATCHED MODS IN IMPORTED ORDER ({0})", matchedIds.Count) + " ===");
            for (int i = 0; i < matchedIds.Count; i++)
                sb.AppendLine("  " + (i + 1) + ". " + matchedIds[i]);
            report.Text = sb.ToString();

            var bodyWrap = new Panel { Dock = DockStyle.Fill, Padding = new Padding(16, 12, 16, 12), BackColor = Ink };
            var frame = new Panel { Dock = DockStyle.Fill, BackColor = Line, Padding = new Padding(1) };
            frame.Controls.Add(report);
            bodyWrap.Controls.Add(frame);

            var footer = new Panel { Dock = DockStyle.Bottom, Height = 56, BackColor = PanelBg, Padding = new Padding(16, 10, 16, 10) };
            var footerTop = new Panel { Dock = DockStyle.Top, Height = 1, BackColor = Line };
            var btnReplace = MakeButton("Replace selection", true, 152);
            btnReplace.Dock = DockStyle.Right;
            btnReplace.Enabled = matchedIds.Count > 0;
            btnReplace.Click += (s, e) => { MergeSelection = false; DialogResult = DialogResult.OK; Close(); };
            var sp1 = new Panel { Dock = DockStyle.Right, Width = 10 };
            var btnMerge = MakeButton("Merge with current", false, 152);
            btnMerge.Dock = DockStyle.Right;
            btnMerge.Enabled = matchedIds.Count > 0;
            btnMerge.Click += (s, e) => { MergeSelection = true; DialogResult = DialogResult.OK; Close(); };
            var sp2 = new Panel { Dock = DockStyle.Right, Width = 10 };
            var btnCancel = MakeButton("Cancel", false, 96);
            btnCancel.Dock = DockStyle.Right;
            btnCancel.Click += (s, e) => { DialogResult = DialogResult.Cancel; Close(); };

            footer.Controls.Add(btnCancel);
            footer.Controls.Add(sp2);
            footer.Controls.Add(btnMerge);
            footer.Controls.Add(sp1);
            footer.Controls.Add(btnReplace);

            Controls.Add(bodyWrap);
            Controls.Add(footer);
            Controls.Add(footerTop);
            Controls.Add(divider);
            Controls.Add(header);
            BridgeText.Apply(this);
        }

        private static Button MakeButton(string text, bool primary, int width)
        {
            var btn = new Button {
                Text = text, Width = width, Height = 34, FlatStyle = FlatStyle.Flat,
                BackColor = primary ? Accent : Raised, ForeColor = Paper, Cursor = Cursors.Hand,
                Font = new Font("Segoe UI", 9f, primary ? FontStyle.Bold : FontStyle.Regular)
            };
            btn.FlatAppearance.BorderSize = 1;
            btn.FlatAppearance.BorderColor = primary ? AccentBright : Edge;
            btn.FlatAppearance.MouseOverBackColor = primary ? AccentBright : Color.FromArgb(39, 45, 56);
            return btn;
        }
    }
}
