using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    internal sealed class ModSandboxOption
    {
        internal string ModId;
        internal string ModName;
        internal string Name;
        internal string Page;
        internal string Type; // boolean, integer, double, enum, string
        internal string DefaultValue;
        internal double? Min;
        internal double? Max;
        internal int NumValues;
        internal string TranslationKey;
        internal string Label;
        internal string Tooltip;
        internal string[] EnumLabels;
    }

    internal static class SandboxOptionsStore
    {
        private static string OverridesFile(string forkRoot)
        {
            return Path.Combine(forkRoot, "workshop-bridge", "runtime", "sandbox-overrides.tsv");
        }

        internal static Dictionary<string, string> LoadOverrides(string forkRoot)
        {
            var map = new Dictionary<string, string>(StringComparer.Ordinal);
            if (string.IsNullOrEmpty(forkRoot))
                return map;
            string path = OverridesFile(forkRoot);
            if (!File.Exists(path))
                return map;
            foreach (string line in File.ReadAllLines(path, Encoding.UTF8))
            {
                if (string.IsNullOrWhiteSpace(line) || line.StartsWith("#", StringComparison.Ordinal))
                    continue;
                int tab = line.IndexOf('\t');
                if (tab <= 0) continue;
                string key = line.Substring(0, tab).Trim();
                string val = line.Substring(tab + 1);
                if (key.Length > 0)
                    map[key] = val;
            }
            return map;
        }

        internal static void SaveOverrides(string forkRoot, Dictionary<string, string> overrides)
        {
            if (string.IsNullOrEmpty(forkRoot))
                return;
            string path = OverridesFile(forkRoot);
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            var lines = new List<string> { "# PZ:RE Workshop Bridge mod sandbox overrides" };
            foreach (var kv in overrides.OrderBy(k => k.Key, StringComparer.Ordinal))
            {
                string cleanVal = (kv.Value ?? "").Replace('\t', ' ').Replace('\r', ' ').Replace('\n', ' ');
                lines.Add(kv.Key + "\t" + cleanVal);
            }
            File.WriteAllLines(path, lines, new UTF8Encoding(false));
        }

        internal static IEnumerable<string> ProfileRows(string forkRoot)
        {
            foreach (var kv in LoadOverrides(forkRoot))
            {
                string cleanVal = (kv.Value ?? "").Replace('\t', ' ').Replace('\r', ' ').Replace('\n', ' ');
                yield return "sandbox-option\t" + kv.Key + "\t" + cleanVal;
            }
        }

        internal static List<ModSandboxOption> ScanOptions(IEnumerable<WorkshopMod> mods, string language)
        {
            var byName = new Dictionary<string, ModSandboxOption>(StringComparer.Ordinal);
            var order = new List<string>();
            foreach (var mod in mods)
            {
                string chosenFile = null;
                foreach (string layer in new[] { "common", mod.ContentVersion }.Distinct(StringComparer.OrdinalIgnoreCase))
                {
                    if (string.IsNullOrEmpty(layer)) continue;
                    string candidate = Path.Combine(mod.Folder, layer, "media", "sandbox-options.txt");
                    if (File.Exists(candidate))
                        chosenFile = candidate;
                }
                if (chosenFile == null)
                    continue;
                // Only load translations for mods that actually declare sandbox-options.txt.
                var translations = LoadTranslations(mod, language);
                foreach (var opt in ParseSandboxFile(chosenFile, mod, translations))
                {
                    if (!byName.ContainsKey(opt.Name))
                        order.Add(opt.Name);
                    byName[opt.Name] = opt;
                }
            }
            return order.Select(k => byName[k]).ToList();
        }

        private static readonly Regex TranslationLineRegex =
            new Regex(@"^\s*""?([A-Za-z0-9_.\-]+)""?\s*[:=]\s*""((?:\\.|[^""])*)""", RegexOptions.Compiled);
        private static readonly Regex BlockCommentRegex =
            new Regex(@"/\*[\s\S]*?\*/", RegexOptions.Compiled);
        private static readonly Regex OptionBlockRegex =
            new Regex(@"option\s+([A-Za-z0-9_.\-]+)\s*=?\s*\{([^}]*)\}", RegexOptions.IgnoreCase | RegexOptions.Compiled);

        private static Dictionary<string, string> LoadTranslations(WorkshopMod mod, string language)
        {
            var map = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            var langs = new List<string> { "EN" };
            if (!string.IsNullOrEmpty(language) && !language.Equals("EN", StringComparison.OrdinalIgnoreCase))
                langs.Add(language);
            foreach (string layer in new[] { "common", mod.ContentVersion }.Distinct(StringComparer.OrdinalIgnoreCase))
            {
                if (string.IsNullOrEmpty(layer)) continue;
                foreach (string lang in langs)
                {
                    string dir = Path.Combine(mod.Folder, layer, "media", "lua", "shared", "Translate", lang);
                    if (!Directory.Exists(dir)) continue;
                    // Build 42 uses Sandbox.json (and legacy/hybrid mods use Sandbox_EN.txt or Sandbox_*.txt/json).
                    var files = new List<string>();
                    try
                    {
                        foreach (string f in Directory.GetFiles(dir, "Sandbox*.*"))
                        {
                            if (f.EndsWith(".txt", StringComparison.OrdinalIgnoreCase) ||
                                f.EndsWith(".json", StringComparison.OrdinalIgnoreCase))
                                files.Add(f);
                        }
                    }
                    catch { }
                    foreach (string file in files)
                    {
                        try
                        {
                            foreach (string raw in File.ReadAllLines(file, Encoding.UTF8))
                            {
                                var m = TranslationLineRegex.Match(raw);
                                if (m.Success)
                                {
                                    string val = m.Groups[2].Value
                                        .Replace("\\\"", "\"")
                                        .Replace("\\n", " ")
                                        .Replace("<LINE>", " ")
                                        .Replace("<BR>", " ")
                                        .Trim();
                                    map[m.Groups[1].Value] = val;
                                }
                            }
                        }
                        catch { }
                    }
                }
            }
            return map;
        }

        private static List<ModSandboxOption> ParseSandboxFile(string path, WorkshopMod mod, Dictionary<string, string> translations)
        {
            var list = new List<ModSandboxOption>();
            string text;
            try { text = File.ReadAllText(path, Encoding.UTF8); }
            catch { return list; }
            text = BlockCommentRegex.Replace(text, "");
            foreach (Match m in OptionBlockRegex.Matches(text))
            {
                string name = m.Groups[1].Value.Trim();
                string body = m.Groups[2].Value;
                var props = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                foreach (string part in body.Split(','))
                {
                    int eq = part.IndexOf('=');
                    if (eq <= 0) continue;
                    string k = part.Substring(0, eq).Trim();
                    string v = part.Substring(eq + 1).Trim();
                    if (k.Length > 0) props[k] = v;
                }
                string type, defVal;
                if (!props.TryGetValue("type", out type) || !props.TryGetValue("default", out defVal))
                    continue;
                type = type.ToLowerInvariant();
                if (type != "boolean" && type != "integer" && type != "double" && type != "enum" && type != "string")
                    continue;

                var opt = new ModSandboxOption {
                    ModId = mod.Id,
                    ModName = mod.Name,
                    Name = name,
                    Type = type,
                    DefaultValue = defVal
                };
                string page;
                if (props.TryGetValue("page", out page) && page.Length > 0)
                {
                    string pageLabel;
                    opt.Page = translations.TryGetValue("Sandbox_" + page, out pageLabel) ? pageLabel : page;
                }
                else
                {
                    opt.Page = mod.Name;
                }
                double d;
                string rawMin, rawMax, rawNum;
                if (props.TryGetValue("min", out rawMin) && double.TryParse(rawMin, NumberStyles.Float, CultureInfo.InvariantCulture, out d))
                    opt.Min = d;
                if (props.TryGetValue("max", out rawMax) && double.TryParse(rawMax, NumberStyles.Float, CultureInfo.InvariantCulture, out d))
                    opt.Max = d;
                int n;
                if (props.TryGetValue("numValues", out rawNum) && int.TryParse(rawNum, NumberStyles.Integer, CultureInfo.InvariantCulture, out n) && n > 0)
                    opt.NumValues = n;
                string tKey;
                props.TryGetValue("translation", out tKey);
                opt.TranslationKey = string.IsNullOrEmpty(tKey) ? name.Replace('.', '_') : tKey;

                string label;
                if (translations.TryGetValue("Sandbox_" + opt.TranslationKey, out label) ||
                    translations.TryGetValue(opt.TranslationKey, out label))
                    opt.Label = label;
                else
                {
                    int dot = name.LastIndexOf('.');
                    opt.Label = dot >= 0 ? name.Substring(dot + 1) : name;
                }
                string tip;
                if (translations.TryGetValue("Sandbox_" + opt.TranslationKey + "_tooltip", out tip) ||
                    translations.TryGetValue(opt.TranslationKey + "_tooltip", out tip))
                    opt.Tooltip = tip;
                else
                    opt.Tooltip = "No description provided by mod. Variable: " + name + " (default: " + defVal + ")";

                if (type == "enum" && opt.NumValues > 0)
                {
                    string enumBase = opt.TranslationKey;
                    string valTrans;
                    if (props.TryGetValue("valueTranslation", out valTrans) && valTrans.Length > 0)
                        enumBase = valTrans;
                    opt.EnumLabels = new string[opt.NumValues];
                    for (int i = 1; i <= opt.NumValues; i++)
                    {
                        string eLabel;
                        if (translations.TryGetValue("Sandbox_" + enumBase + "_option" + i, out eLabel))
                            opt.EnumLabels[i - 1] = i + " - " + eLabel;
                        else
                            opt.EnumLabels[i - 1] = "Option " + i;
                    }
                }
                list.Add(opt);
            }
            return list;
        }
    }

    internal sealed class SandboxOptionsDialog : Form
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
        private static readonly Color Chosen = Color.FromArgb(46, 20, 24);
        private static readonly Color Raised = Color.FromArgb(28, 32, 40);

        private readonly List<ModSandboxOption> allOptions;
        private readonly Dictionary<string, string> workingOverrides;
        private readonly Dictionary<string, int> pageTotals = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        private readonly Dictionary<string, int> pageModified = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        private readonly Font badgeFont = new Font("Segoe UI", 8.2f, FontStyle.Bold);
        private readonly ListBox pageList = new ListBox();
        private readonly TextBox searchBox = new TextBox();
        private readonly CheckBox modifiedOnly = new CheckBox { Text = "Modified only", AutoSize = true, ForeColor = Paper };
        private readonly DataGridView grid = new DataGridView();
        private readonly Label hintTitle = new Label { Dock = DockStyle.Top, Height = 22, ForeColor = Paper, Font = new Font("Segoe UI", 9.2f, FontStyle.Bold), AutoEllipsis = true };
        private readonly Label hintLabel = new Label { Dock = DockStyle.Fill, ForeColor = Muted, TextAlign = ContentAlignment.TopLeft };
        private readonly Label summaryLabel = new Label { AutoSize = true, ForeColor = Muted, Anchor = AnchorStyles.Left };
        private readonly Timer searchTimer = new Timer { Interval = 140 };
        private List<string> pages = new List<string>();
        private List<ModSandboxOption> visibleOptions = new List<ModSandboxOption>();
        private bool updatingGrid;

        internal Dictionary<string, string> ResultOverrides { get { return workingOverrides; } }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try { int dark = 1; DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int)); } catch { }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                searchTimer.Dispose();
                badgeFont.Dispose();
            }
            base.Dispose(disposing);
        }

        internal SandboxOptionsDialog(List<ModSandboxOption> options, Dictionary<string, string> currentOverrides, Icon icon)
        {
            allOptions = options;
            workingOverrides = new Dictionary<string, string>(currentOverrides, StringComparer.Ordinal);
            Text = "PZ: RE — Mod Sandbox Options";
            Icon = icon;
            AutoScaleMode = AutoScaleMode.Dpi;
            StartPosition = FormStartPosition.CenterParent;
            MinimumSize = new Size(880, 560);
            ClientSize = new Size(1020, 680);
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Ink;
            ForeColor = Paper;
            DoubleBuffered = true;

            foreach (var o in allOptions)
            {
                int c;
                pageTotals[o.Page] = pageTotals.TryGetValue(o.Page, out c) ? c + 1 : 1;
            }
            RebuildModifiedCounts();

            var header = new Panel { Dock = DockStyle.Top, Height = 64, BackColor = PanelBg, Padding = new Padding(18, 12, 18, 10) };
            header.Controls.Add(new Label {
                Text = "MOD SANDBOX OPTIONS", AutoSize = true, Location = new Point(18, 12),
                Font = new Font("Segoe UI", 13.5f, FontStyle.Bold), ForeColor = Paper
            });
            header.Controls.Add(new Label {
                Text = "Pre-configure mod sandbox settings before launching PZ: RE. Click a value cell to edit or toggle.",
                AutoSize = true, Location = new Point(19, 39), Font = new Font("Segoe UI", 8.5f), ForeColor = Muted
            });
            var divider = new Panel { Dock = DockStyle.Top, Height = 2, BackColor = Accent };

            var topBar = new FlowLayoutPanel {
                Dock = DockStyle.Top, Height = 44, BackColor = Ink, Padding = new Padding(14, 8, 14, 4), WrapContents = false
            };
            topBar.Controls.Add(new Label { Text = "Search:", AutoSize = true, ForeColor = Muted, Margin = new Padding(0, 6, 8, 0) });
            searchBox.Width = 280;
            searchBox.BackColor = FieldBg;
            searchBox.ForeColor = Paper;
            searchBox.BorderStyle = BorderStyle.FixedSingle;
            searchBox.TextChanged += (s, e) => { searchTimer.Stop(); searchTimer.Start(); };
            searchTimer.Tick += (s, e) => { searchTimer.Stop(); PopulateGrid(); };
            topBar.Controls.Add(searchBox);
            modifiedOnly.Margin = new Padding(14, 5, 0, 0);
            modifiedOnly.CheckedChanged += (s, e) => PopulateGrid();
            topBar.Controls.Add(modifiedOnly);

            var split = new SplitContainer {
                Dock = DockStyle.Fill, Orientation = Orientation.Vertical, SplitterDistance = 248,
                BackColor = Line, SplitterWidth = 1, Panel1MinSize = 180
            };
            split.Panel1.BackColor = PanelBg;
            split.Panel2.BackColor = Ink;

            pageList.Dock = DockStyle.Fill;
            pageList.BackColor = PanelBg;
            pageList.ForeColor = Paper;
            pageList.BorderStyle = BorderStyle.None;
            pageList.DrawMode = DrawMode.OwnerDrawFixed;
            pageList.ItemHeight = 32;
            pageList.DrawItem += DrawPageItem;
            pageList.SelectedIndexChanged += (s, e) => PopulateGrid();
            split.Panel1.Controls.Add(pageList);

            ConfigureGrid();
            var hintBar = new Panel { Dock = DockStyle.Bottom, Height = 74, BackColor = PanelBg, Padding = new Padding(14, 6, 14, 6) };
            var hintTop = new Panel { Dock = DockStyle.Top, Height = 1, BackColor = Line };
            var hintAccent = new Panel { Dock = DockStyle.Left, Width = 3, BackColor = Accent };
            hintBar.Controls.Add(hintLabel);
            hintBar.Controls.Add(hintTitle);
            hintBar.Controls.Add(hintAccent);
            hintBar.Controls.Add(hintTop);
            split.Panel2.Controls.Add(grid);
            split.Panel2.Controls.Add(hintBar);

            var footer = new Panel { Dock = DockStyle.Bottom, Height = 54, BackColor = PanelBg, Padding = new Padding(16, 10, 16, 10) };
            var footerTop = new Panel { Dock = DockStyle.Top, Height = 1, BackColor = Line };
            var btnResetAll = MakeButton("Reset all to defaults", false, 160);
            btnResetAll.Dock = DockStyle.Left;
            btnResetAll.Click += (s, e) =>
            {
                workingOverrides.Clear();
                RebuildModifiedCounts();
                pageList.Invalidate();
                PopulateGrid();
            };
            var btnSave = MakeButton("Save options", true, 134);
            btnSave.Dock = DockStyle.Right;
            btnSave.Click += (s, e) =>
            {
                if (grid.IsCurrentCellInEditMode) grid.EndEdit();
                DialogResult = DialogResult.OK;
                Close();
            };
            var spacer = new Panel { Dock = DockStyle.Right, Width = 10 };
            var btnCancel = MakeButton("Cancel", false, 96);
            btnCancel.Dock = DockStyle.Right;
            btnCancel.Click += (s, e) => { DialogResult = DialogResult.Cancel; Close(); };
            summaryLabel.Dock = DockStyle.Fill;
            summaryLabel.TextAlign = ContentAlignment.MiddleCenter;

            footer.Controls.Add(summaryLabel);
            footer.Controls.Add(btnResetAll);
            footer.Controls.Add(btnCancel);
            footer.Controls.Add(spacer);
            footer.Controls.Add(btnSave);

            Controls.Add(split);
            Controls.Add(topBar);
            Controls.Add(footer);
            Controls.Add(footerTop);
            Controls.Add(divider);
            Controls.Add(header);
            BridgeText.Apply(this);

            pages = new List<string> { BridgeText.T("All Mods") };
            pages.AddRange(pageTotals.Keys.OrderBy(p => p, StringComparer.OrdinalIgnoreCase));
            foreach (string p in pages)
                pageList.Items.Add(p);
            UpdateSummary();
            // Default to the first individual mod page when there are many mods so the view is immediately focused.
            if (pageList.Items.Count > 1)
                pageList.SelectedIndex = 1;
            else if (pageList.Items.Count > 0)
                pageList.SelectedIndex = 0;
        }

        private void ConfigureGrid()
        {
            grid.Dock = DockStyle.Fill;
            grid.VirtualMode = true;
            grid.AllowUserToAddRows = false;
            grid.AllowUserToDeleteRows = false;
            grid.AllowUserToResizeRows = false;
            grid.AutoGenerateColumns = false;
            grid.RowHeadersVisible = false;
            grid.MultiSelect = false;
            grid.SelectionMode = DataGridViewSelectionMode.FullRowSelect;
            grid.BorderStyle = BorderStyle.None;
            grid.BackgroundColor = FieldBg;
            grid.GridColor = Line;
            grid.EnableHeadersVisualStyles = false;
            grid.ColumnHeadersBorderStyle = DataGridViewHeaderBorderStyle.None;
            grid.CellBorderStyle = DataGridViewCellBorderStyle.SingleHorizontal;
            grid.ColumnHeadersHeight = 36;
            grid.ColumnHeadersHeightSizeMode = DataGridViewColumnHeadersHeightSizeMode.DisableResizing;
            grid.RowTemplate.Height = 32;
            grid.DefaultCellStyle.BackColor = PanelBg;
            grid.DefaultCellStyle.ForeColor = Paper;
            grid.DefaultCellStyle.SelectionBackColor = Chosen;
            grid.DefaultCellStyle.SelectionForeColor = Paper;
            grid.DefaultCellStyle.Padding = new Padding(8, 0, 6, 0);
            grid.AlternatingRowsDefaultCellStyle.BackColor = FieldBg;
            grid.AlternatingRowsDefaultCellStyle.SelectionBackColor = Chosen;
            grid.AlternatingRowsDefaultCellStyle.SelectionForeColor = Paper;
            grid.ColumnHeadersDefaultCellStyle.BackColor = Raised;
            grid.ColumnHeadersDefaultCellStyle.ForeColor = Paper;
            grid.ColumnHeadersDefaultCellStyle.SelectionBackColor = Raised;
            grid.ColumnHeadersDefaultCellStyle.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            grid.ColumnHeadersDefaultCellStyle.Padding = new Padding(8, 0, 6, 0);
            typeof(DataGridView).GetProperty("DoubleBuffered", BindingFlags.Instance | BindingFlags.NonPublic)
                .SetValue(grid, true, null);

            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Mod / Page", Width = 150, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Option", AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Value", Width = 210, ReadOnly = false });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Default", Width = 110, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "", Width = 64, ReadOnly = true });
            grid.Columns[4].DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleCenter;

            grid.ShowCellToolTips = true;
            grid.CellToolTipTextNeeded += (s, e) =>
            {
                if (e.RowIndex >= 0 && e.RowIndex < visibleOptions.Count)
                    e.ToolTipText = visibleOptions[e.RowIndex].Tooltip;
            };
            grid.CellValueNeeded += OnCellValueNeeded;
            grid.CellValuePushed += OnCellValuePushed;
            grid.CellFormatting += OnCellFormatting;
            grid.CellClick += OnCellClick;
            grid.CellDoubleClick += OnCellDoubleClick;
            grid.SelectionChanged += (s, e) => UpdateHint();
            grid.DataError += (s, e) => { e.ThrowException = false; };
        }

        private void RebuildModifiedCounts()
        {
            pageModified.Clear();
            foreach (var o in allOptions)
            {
                if (workingOverrides.ContainsKey(o.Name))
                {
                    int c;
                    pageModified[o.Page] = pageModified.TryGetValue(o.Page, out c) ? c + 1 : 1;
                }
            }
        }

        private void UpdateSummary()
        {
            int modCount = 0;
            foreach (int c in pageModified.Values) modCount += c;
            summaryLabel.Text = BridgeText.F("{0} options across {1} mod pages   ·   {2} modified", allOptions.Count, pageTotals.Count, modCount);
            summaryLabel.ForeColor = modCount > 0 ? AccentBright : Muted;
        }

        private void UpdateHint()
        {
            if (grid.CurrentRow == null || grid.CurrentRow.Index < 0 || grid.CurrentRow.Index >= visibleOptions.Count)
            {
                hintTitle.Text = BridgeText.T(allOptions.Count == 0 ? "No custom sandbox options" : "Select an option");
                hintLabel.Text = BridgeText.T(allOptions.Count == 0
                    ? "None of your currently checked mods declare custom sandbox-options.txt settings."
                    : "Click any option to see its full description and default value. Click Value to toggle booleans/enums or edit numbers/text.");
                return;
            }
            var o = visibleOptions[grid.CurrentRow.Index];
            string range = (o.Type == "integer" || o.Type == "double") && (o.Min.HasValue || o.Max.HasValue)
                ? ", range " + (o.Min.HasValue ? o.Min.Value.ToString(CultureInfo.InvariantCulture) : "...") + ".." +
                  (o.Max.HasValue ? o.Max.Value.ToString(CultureInfo.InvariantCulture) : "...")
                : "";
            hintTitle.Text = o.Label + "   [" + o.Name + "  ·  " + o.Type + range + "  ·  " + BridgeText.T("default:") + " " + FormatDisplayValue(o, o.DefaultValue) + "]";
            hintLabel.Text = o.Tooltip;
        }

        private void DrawPageItem(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0) return;
            string page = pages[e.Index];
            bool selected = (e.State & DrawItemState.Selected) != 0;
            using (var bg = new SolidBrush(selected ? Chosen : PanelBg))
                e.Graphics.FillRectangle(bg, e.Bounds);
            if (selected)
                using (var bar = new SolidBrush(Accent))
                    e.Graphics.FillRectangle(bar, e.Bounds.Left, e.Bounds.Top, 3, e.Bounds.Height);
            int count = e.Index == 0 ? allOptions.Count : (pageTotals.ContainsKey(page) ? pageTotals[page] : 0);
            int modified = 0;
            if (e.Index == 0)
            {
                foreach (int c in pageModified.Values) modified += c;
            }
            else
            {
                pageModified.TryGetValue(page, out modified);
            }
            string badge = modified > 0 ? modified + "/" + count : count.ToString(CultureInfo.InvariantCulture);
            var textRect = new Rectangle(e.Bounds.Left + 12, e.Bounds.Top, e.Bounds.Width - 64, e.Bounds.Height);
            var badgeRect = new Rectangle(e.Bounds.Right - 54, e.Bounds.Top, 46, e.Bounds.Height);
            TextRenderer.DrawText(e.Graphics, page, Font, textRect, selected ? Paper : Muted, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            TextRenderer.DrawText(e.Graphics, badge, badgeFont, badgeRect, modified > 0 ? AccentBright : Muted, TextFormatFlags.VerticalCenter | TextFormatFlags.Right);
        }

        private void PopulateGrid()
        {
            if (updatingGrid) return;
            updatingGrid = true;
            try
            {
                string selectedPage = pageList.SelectedIndex > 0 ? pages[pageList.SelectedIndex] : null;
                string query = searchBox.Text.Trim();
                bool onlyMod = modifiedOnly.Checked;
                visibleOptions = new List<ModSandboxOption>();
                foreach (var o in allOptions)
                {
                    if (selectedPage != null && !o.Page.Equals(selectedPage, StringComparison.OrdinalIgnoreCase)) continue;
                    if (onlyMod && !workingOverrides.ContainsKey(o.Name)) continue;
                    if (query.Length > 0 &&
                        o.Label.IndexOf(query, StringComparison.OrdinalIgnoreCase) < 0 &&
                        o.Name.IndexOf(query, StringComparison.OrdinalIgnoreCase) < 0 &&
                        o.Page.IndexOf(query, StringComparison.OrdinalIgnoreCase) < 0) continue;
                    visibleOptions.Add(o);
                }
                grid.Columns[0].Visible = selectedPage == null;
                grid.RowCount = 0;
                grid.RowCount = visibleOptions.Count;
                UpdateSummary();
                UpdateHint();
            }
            finally { updatingGrid = false; }
        }

        private string CurrentRawValue(ModSandboxOption o)
        {
            string v;
            return workingOverrides.TryGetValue(o.Name, out v) ? v : o.DefaultValue;
        }

        private static string FormatDisplayValue(ModSandboxOption o, string raw)
        {
            if (o.Type == "boolean")
                return raw.Equals("true", StringComparison.OrdinalIgnoreCase) ? BridgeText.T("Enabled (true)") : BridgeText.T("Disabled (false)");
            if (o.Type == "enum" && o.EnumLabels != null && o.EnumLabels.Length > 0)
            {
                int idx;
                if (int.TryParse(raw, NumberStyles.Integer, CultureInfo.InvariantCulture, out idx) && idx >= 1 && idx <= o.EnumLabels.Length)
                    return o.EnumLabels[idx - 1];
            }
            return raw;
        }

        private void OnCellValueNeeded(object sender, DataGridViewCellValueEventArgs e)
        {
            if (e.RowIndex < 0 || e.RowIndex >= visibleOptions.Count) return;
            var o = visibleOptions[e.RowIndex];
            switch (e.ColumnIndex)
            {
                case 0: e.Value = o.Page; break;
                case 1: e.Value = o.Label; break;
                case 2: e.Value = FormatDisplayValue(o, CurrentRawValue(o)); break;
                case 3: e.Value = FormatDisplayValue(o, o.DefaultValue); break;
                case 4: e.Value = workingOverrides.ContainsKey(o.Name) ? BridgeText.T("Reset") : ""; break;
            }
        }

        private void OnCellFormatting(object sender, DataGridViewCellFormattingEventArgs e)
        {
            if (e.RowIndex < 0 || e.RowIndex >= visibleOptions.Count) return;
            var o = visibleOptions[e.RowIndex];
            bool modified = workingOverrides.ContainsKey(o.Name);
            if (e.ColumnIndex == 1 || e.ColumnIndex == 2)
                e.CellStyle.ForeColor = modified ? AccentBright : Paper;
            else if (e.ColumnIndex == 3)
                e.CellStyle.ForeColor = Muted;
            else if (e.ColumnIndex == 4)
                e.CellStyle.ForeColor = modified ? AccentBright : Muted;
        }

        private void SetOptionValue(ModSandboxOption o, string raw)
        {
            if (string.Equals(raw, o.DefaultValue, StringComparison.OrdinalIgnoreCase))
                workingOverrides.Remove(o.Name);
            else
                workingOverrides[o.Name] = raw;
            RebuildModifiedCounts();
            UpdateSummary();
            pageList.Invalidate();
            grid.InvalidateRow(grid.CurrentRow != null ? grid.CurrentRow.Index : 0);
        }

        private void OnCellClick(object sender, DataGridViewCellEventArgs e)
        {
            if (e.RowIndex < 0 || e.RowIndex >= visibleOptions.Count) return;
            var o = visibleOptions[e.RowIndex];
            if (e.ColumnIndex == 4 && workingOverrides.ContainsKey(o.Name))
            {
                workingOverrides.Remove(o.Name);
                RebuildModifiedCounts();
                UpdateSummary();
                pageList.Invalidate();
                grid.InvalidateRow(e.RowIndex);
                return;
            }
            if (e.ColumnIndex == 2)
            {
                if (o.Type == "boolean")
                {
                    bool cur = CurrentRawValue(o).Equals("true", StringComparison.OrdinalIgnoreCase);
                    SetOptionValue(o, cur ? "false" : "true");
                    grid.InvalidateRow(e.RowIndex);
                }
                else if (o.Type == "enum" && o.EnumLabels != null && o.EnumLabels.Length > 0)
                {
                    ShowEnumMenu(o, e.RowIndex, e.ColumnIndex);
                }
                else
                {
                    grid.BeginEdit(true);
                }
            }
        }

        private void OnCellDoubleClick(object sender, DataGridViewCellEventArgs e)
        {
            if (e.RowIndex < 0 || e.RowIndex >= visibleOptions.Count || e.ColumnIndex == 2 || e.ColumnIndex == 4) return;
            var o = visibleOptions[e.RowIndex];
            if (o.Type == "boolean")
            {
                bool cur = CurrentRawValue(o).Equals("true", StringComparison.OrdinalIgnoreCase);
                SetOptionValue(o, cur ? "false" : "true");
                grid.InvalidateRow(e.RowIndex);
            }
            else if (o.Type == "enum" && o.EnumLabels != null && o.EnumLabels.Length > 0)
            {
                ShowEnumMenu(o, e.RowIndex, 2);
            }
            else
            {
                grid.CurrentCell = grid.Rows[e.RowIndex].Cells[2];
                grid.BeginEdit(true);
            }
        }

        private void ShowEnumMenu(ModSandboxOption o, int rowIdx, int colIdx)
        {
            var menu = new ContextMenuStrip { BackColor = PanelBg, ForeColor = Paper, ShowImageMargin = false };
            string curRaw = CurrentRawValue(o);
            for (int i = 0; i < o.EnumLabels.Length; i++)
            {
                int val = i + 1;
                string label = o.EnumLabels[i];
                var item = new ToolStripMenuItem(label) {
                    BackColor = curRaw == val.ToString(CultureInfo.InvariantCulture) ? Chosen : PanelBg,
                    ForeColor = Paper
                };
                item.Click += (s, ev) =>
                {
                    SetOptionValue(o, val.ToString(CultureInfo.InvariantCulture));
                    grid.InvalidateRow(rowIdx);
                };
                menu.Items.Add(item);
            }
            var rect = grid.GetCellDisplayRectangle(colIdx, rowIdx, true);
            menu.Show(grid, new Point(rect.Left, rect.Bottom));
        }

        private void OnCellValuePushed(object sender, DataGridViewCellValueEventArgs e)
        {
            if (e.ColumnIndex != 2 || e.RowIndex < 0 || e.RowIndex >= visibleOptions.Count) return;
            var o = visibleOptions[e.RowIndex];
            string text = (e.Value ?? "").ToString().Trim();
            if (o.Type == "boolean")
            {
                bool b = text.Equals("true", StringComparison.OrdinalIgnoreCase) || text == "1" ||
                    text.StartsWith("enabled", StringComparison.OrdinalIgnoreCase) || text == BridgeText.T("Enabled (true)");
                SetOptionValue(o, b ? "true" : "false");
            }
            else if (o.Type == "integer")
            {
                int v;
                if (!int.TryParse(text, NumberStyles.Integer, CultureInfo.InvariantCulture, out v)) return;
                if (o.Min.HasValue && v < (int)o.Min.Value) v = (int)o.Min.Value;
                if (o.Max.HasValue && v > (int)o.Max.Value) v = (int)o.Max.Value;
                SetOptionValue(o, v.ToString(CultureInfo.InvariantCulture));
            }
            else if (o.Type == "double")
            {
                double v;
                if (!double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out v) || double.IsNaN(v) || double.IsInfinity(v)) return;
                if (o.Min.HasValue && v < o.Min.Value) v = o.Min.Value;
                if (o.Max.HasValue && v > o.Max.Value) v = o.Max.Value;
                SetOptionValue(o, v.ToString("0.####", CultureInfo.InvariantCulture));
            }
            else if (o.Type == "enum")
            {
                int v;
                if (int.TryParse(text, NumberStyles.Integer, CultureInfo.InvariantCulture, out v))
                {
                    if (v < 1) v = 1;
                    if (o.NumValues > 0 && v > o.NumValues) v = o.NumValues;
                    SetOptionValue(o, v.ToString(CultureInfo.InvariantCulture));
                }
            }
            else
            {
                SetOptionValue(o, text);
            }
            grid.InvalidateRow(e.RowIndex);
        }

        private static Button MakeButton(string text, bool primary, int width)
        {
            var btn = new Button {
                Text = text, Width = width, Height = 32, FlatStyle = FlatStyle.Flat,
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
