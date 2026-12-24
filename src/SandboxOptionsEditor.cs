using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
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
                var translations = LoadTranslations(mod, language);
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
                foreach (var opt in ParseSandboxFile(chosenFile, mod, translations))
                {
                    if (!byName.ContainsKey(opt.Name))
                        order.Add(opt.Name);
                    byName[opt.Name] = opt;
                }
            }
            return order.Select(k => byName[k]).ToList();
        }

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
                    string file = Path.Combine(mod.Folder, layer, "media", "lua", "shared", "Translate", lang, "Sandbox_" + lang + ".txt");
                    if (!File.Exists(file)) continue;
                    try
                    {
                        foreach (string raw in File.ReadAllLines(file, Encoding.UTF8))
                        {
                            var m = Regex.Match(raw, @"^\s*([A-Za-z0-9_.\-]+)\s*=\s*""((?:\\.|[^""])*)""");
                            if (m.Success)
                                map[m.Groups[1].Value] = m.Groups[2].Value.Replace("\\\"", "\"").Replace("\\n", " ");
                        }
                    }
                    catch { }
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
            text = Regex.Replace(text, @"/\*[\s\S]*?\*/", "");
            var matches = Regex.Matches(text, @"option\s+([A-Za-z0-9_.\-]+)\s*=?\s*\{([^}]*)\}", RegexOptions.IgnoreCase);
            foreach (Match m in matches)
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
                if (translations.TryGetValue("Sandbox_" + opt.TranslationKey, out label))
                    opt.Label = label;
                else
                {
                    int dot = name.LastIndexOf('.');
                    opt.Label = dot >= 0 ? name.Substring(dot + 1) : name;
                }
                string tip;
                if (translations.TryGetValue("Sandbox_" + opt.TranslationKey + "_tooltip", out tip))
                    opt.Tooltip = tip;
                else
                    opt.Tooltip = name + " (default: " + defVal + ")";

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
        private readonly ListBox pageList = new ListBox();
        private readonly TextBox searchBox = new TextBox();
        private readonly CheckBox modifiedOnly = new CheckBox { Text = "Modified only", AutoSize = true, ForeColor = Paper };
        private readonly Panel scrollHost = new Panel { Dock = DockStyle.Fill, AutoScroll = true, BackColor = Ink, Padding = new Padding(12) };
        private readonly Label summaryLabel = new Label { AutoSize = true, ForeColor = Muted, Anchor = AnchorStyles.Left };
        private readonly ToolTip tips = new ToolTip { AutoPopDelay = 12000 };
        private List<string> pages = new List<string>();

        internal Dictionary<string, string> ResultOverrides { get { return workingOverrides; } }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try { int dark = 1; DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int)); } catch { }
        }

        internal SandboxOptionsDialog(List<ModSandboxOption> options, Dictionary<string, string> currentOverrides, Icon icon)
        {
            allOptions = options;
            workingOverrides = new Dictionary<string, string>(currentOverrides, StringComparer.Ordinal);
            Text = "PZ: RE — Mod Sandbox Options";
            Icon = icon;
            AutoScaleMode = AutoScaleMode.Dpi;
            StartPosition = FormStartPosition.CenterParent;
            MinimumSize = new Size(860, 560);
            ClientSize = new Size(980, 660);
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Ink;
            ForeColor = Paper;
            DoubleBuffered = true;

            var header = new Panel { Dock = DockStyle.Top, Height = 64, BackColor = PanelBg, Padding = new Padding(18, 12, 18, 10) };
            header.Controls.Add(new Label {
                Text = "MOD SANDBOX OPTIONS", AutoSize = true, Location = new Point(18, 12),
                Font = new Font("Segoe UI", 13.5f, FontStyle.Bold), ForeColor = Paper
            });
            header.Controls.Add(new Label {
                Text = "Pre-configure mod sandbox settings before launching PZ: RE. Overrides apply automatically on world start.",
                AutoSize = true, Location = new Point(19, 39), Font = new Font("Segoe UI", 8.5f), ForeColor = Muted
            });
            var divider = new Panel { Dock = DockStyle.Top, Height = 2, BackColor = Accent };

            var topBar = new FlowLayoutPanel {
                Dock = DockStyle.Top, Height = 44, BackColor = Ink, Padding = new Padding(14, 8, 14, 4), WrapContents = false
            };
            topBar.Controls.Add(new Label { Text = "Search:", AutoSize = true, ForeColor = Muted, Margin = new Padding(0, 6, 8, 0) });
            searchBox.Width = 260;
            searchBox.BackColor = FieldBg;
            searchBox.ForeColor = Paper;
            searchBox.BorderStyle = BorderStyle.FixedSingle;
            searchBox.TextChanged += (s, e) => RenderCurrentPage();
            topBar.Controls.Add(searchBox);
            modifiedOnly.Margin = new Padding(14, 5, 0, 0);
            modifiedOnly.CheckedChanged += (s, e) => RenderCurrentPage();
            topBar.Controls.Add(modifiedOnly);

            var split = new SplitContainer {
                Dock = DockStyle.Fill, Orientation = Orientation.Vertical, SplitterDistance = 240,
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
            pageList.SelectedIndexChanged += (s, e) => RenderCurrentPage();
            split.Panel1.Controls.Add(pageList);
            split.Panel2.Controls.Add(scrollHost);

            var footer = new Panel { Dock = DockStyle.Bottom, Height = 54, BackColor = PanelBg, Padding = new Padding(16, 10, 16, 10) };
            var footerTop = new Panel { Dock = DockStyle.Top, Height = 1, BackColor = Line };
            var btnResetAll = MakeButton("Reset all to defaults", false, 160);
            btnResetAll.Dock = DockStyle.Left;
            btnResetAll.Click += (s, e) =>
            {
                workingOverrides.Clear();
                RefreshPageList();
                RenderCurrentPage();
            };
            var btnSave = MakeButton("Save options", true, 134);
            btnSave.Dock = DockStyle.Right;
            btnSave.Click += (s, e) => { DialogResult = DialogResult.OK; Close(); };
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

            pages = new List<string> { "All Mods" };
            pages.AddRange(allOptions.Select(o => o.Page).Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(p => p, StringComparer.OrdinalIgnoreCase));
            RefreshPageList();
            if (pageList.Items.Count > 0)
                pageList.SelectedIndex = 0;
        }

        private void RefreshPageList()
        {
            int sel = pageList.SelectedIndex;
            pageList.BeginUpdate();
            pageList.Items.Clear();
            foreach (string p in pages)
                pageList.Items.Add(p);
            pageList.EndUpdate();
            if (sel >= 0 && sel < pageList.Items.Count)
                pageList.SelectedIndex = sel;
            UpdateSummary();
        }

        private void UpdateSummary()
        {
            int modCount = allOptions.Count(o => workingOverrides.ContainsKey(o.Name));
            summaryLabel.Text = allOptions.Count + " options across " + Math.Max(0, pages.Count - 1) + " mod pages   ·   " + modCount + " modified";
            summaryLabel.ForeColor = modCount > 0 ? AccentBright : Muted;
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
            int count = e.Index == 0 ? allOptions.Count : allOptions.Count(o => o.Page.Equals(page, StringComparison.OrdinalIgnoreCase));
            int modified = e.Index == 0
                ? allOptions.Count(o => workingOverrides.ContainsKey(o.Name))
                : allOptions.Count(o => o.Page.Equals(page, StringComparison.OrdinalIgnoreCase) && workingOverrides.ContainsKey(o.Name));
            string badge = modified > 0 ? modified + "/" + count : count.ToString();
            var textRect = new Rectangle(e.Bounds.Left + 12, e.Bounds.Top, e.Bounds.Width - 62, e.Bounds.Height);
            var badgeRect = new Rectangle(e.Bounds.Right - 52, e.Bounds.Top, 44, e.Bounds.Height);
            TextRenderer.DrawText(e.Graphics, page, Font, textRect, selected ? Paper : Muted, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            TextRenderer.DrawText(e.Graphics, badge, new Font("Segoe UI", 8.2f, FontStyle.Bold), badgeRect, modified > 0 ? AccentBright : Muted, TextFormatFlags.VerticalCenter | TextFormatFlags.Right);
        }

        private void RenderCurrentPage()
        {
            scrollHost.SuspendLayout();
            scrollHost.Controls.Clear();
            string selectedPage = pageList.SelectedIndex > 0 ? pages[pageList.SelectedIndex] : null;
            string query = searchBox.Text.Trim();
            var visible = allOptions.Where(o =>
                (selectedPage == null || o.Page.Equals(selectedPage, StringComparison.OrdinalIgnoreCase)) &&
                (!modifiedOnly.Checked || workingOverrides.ContainsKey(o.Name)) &&
                (query.Length == 0 || o.Label.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0 ||
                 o.Name.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0 ||
                 o.Page.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0)).ToList();

            if (visible.Count == 0)
            {
                scrollHost.Controls.Add(new Label {
                    Text = allOptions.Count == 0
                        ? "None of your currently checked mods declare custom sandbox-options.txt settings."
                        : "No sandbox options match the current filter.",
                    AutoSize = true, ForeColor = Muted, Location = new Point(16, 16)
                });
                scrollHost.ResumeLayout();
                return;
            }

            var table = new TableLayoutPanel {
                Dock = DockStyle.Top, AutoSize = true, ColumnCount = 3, BackColor = Ink, Padding = new Padding(0, 0, 12, 16)
            };
            table.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            table.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 220));
            table.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 62));

            int rowIdx = 0;
            foreach (var opt in visible)
            {
                string currentVal;
                bool isOverridden = workingOverrides.TryGetValue(opt.Name, out currentVal);
                if (!isOverridden) currentVal = opt.DefaultValue;

                var lbl = new Label {
                    Text = (selectedPage == null ? "[" + opt.Page + "]  " : "") + opt.Label,
                    AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(4, 8, 8, 8),
                    ForeColor = isOverridden ? AccentBright : Paper
                };
                tips.SetToolTip(lbl, opt.Tooltip);
                Control editor = BuildEditor(opt, currentVal, lbl);
                var resetBtn = MakeButton("Reset", false, 54);
                resetBtn.Height = 26;
                resetBtn.Margin = new Padding(6, 5, 0, 5);
                resetBtn.Enabled = isOverridden;
                resetBtn.Click += (s, e) =>
                {
                    workingOverrides.Remove(opt.Name);
                    UpdateSummary();
                    pageList.Invalidate();
                    RenderCurrentPage();
                };

                table.RowStyles.Add(new RowStyle(SizeType.AutoSize));
                table.Controls.Add(lbl, 0, rowIdx);
                table.Controls.Add(editor, 1, rowIdx);
                table.Controls.Add(resetBtn, 2, rowIdx);
                rowIdx++;
            }
            scrollHost.Controls.Add(table);
            scrollHost.ResumeLayout();
            UpdateSummary();
        }

        private Control BuildEditor(ModSandboxOption opt, string currentVal, Label label)
        {
            Action<string> setVal = val =>
            {
                if (string.Equals(val, opt.DefaultValue, StringComparison.OrdinalIgnoreCase))
                    workingOverrides.Remove(opt.Name);
                else
                    workingOverrides[opt.Name] = val;
                label.ForeColor = workingOverrides.ContainsKey(opt.Name) ? AccentBright : Paper;
                UpdateSummary();
                pageList.Invalidate();
            };

            if (opt.Type == "boolean")
            {
                var cb = new CheckBox {
                    Text = currentVal.Equals("true", StringComparison.OrdinalIgnoreCase) ? "Enabled" : "Disabled",
                    Checked = currentVal.Equals("true", StringComparison.OrdinalIgnoreCase),
                    ForeColor = Paper, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(4, 7, 4, 4)
                };
                cb.CheckedChanged += (s, e) =>
                {
                    cb.Text = cb.Checked ? "Enabled" : "Disabled";
                    setVal(cb.Checked ? "true" : "false");
                };
                return cb;
            }
            if (opt.Type == "enum" && opt.EnumLabels != null && opt.EnumLabels.Length > 0)
            {
                var box = new ComboBox {
                    DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat,
                    BackColor = FieldBg, ForeColor = Paper, Width = 208, Anchor = AnchorStyles.Left, Margin = new Padding(4, 5, 4, 4)
                };
                box.Items.AddRange(opt.EnumLabels);
                int idx;
                if (!int.TryParse(currentVal, NumberStyles.Integer, CultureInfo.InvariantCulture, out idx)) idx = 1;
                box.SelectedIndex = Math.Max(0, Math.Min(opt.EnumLabels.Length - 1, idx - 1));
                box.SelectedIndexChanged += (s, e) => setVal((box.SelectedIndex + 1).ToString(CultureInfo.InvariantCulture));
                return box;
            }
            if (opt.Type == "integer" || opt.Type == "double")
            {
                var num = new NumericUpDown {
                    BackColor = FieldBg, ForeColor = Paper, Width = 140, Anchor = AnchorStyles.Left, Margin = new Padding(4, 5, 4, 4),
                    DecimalPlaces = opt.Type == "double" ? 2 : 0,
                    Increment = opt.Type == "double" ? 0.1m : 1m,
                    Minimum = opt.Min.HasValue ? ClampDecimal(opt.Min.Value) : -1000000m,
                    Maximum = opt.Max.HasValue ? ClampDecimal(opt.Max.Value) : 1000000m
                };
                double parsed;
                if (!double.TryParse(currentVal, NumberStyles.Float, CultureInfo.InvariantCulture, out parsed)) parsed = 0;
                decimal clamped = ClampDecimal(parsed);
                if (clamped < num.Minimum) clamped = num.Minimum;
                if (clamped > num.Maximum) clamped = num.Maximum;
                num.Value = clamped;
                num.ValueChanged += (s, e) => setVal(opt.Type == "integer"
                    ? ((int)Math.Round(num.Value)).ToString(CultureInfo.InvariantCulture)
                    : num.Value.ToString("0.####", CultureInfo.InvariantCulture));
                return num;
            }
            var tb = new TextBox {
                Text = currentVal, BackColor = FieldBg, ForeColor = Paper, BorderStyle = BorderStyle.FixedSingle,
                Width = 208, Anchor = AnchorStyles.Left, Margin = new Padding(4, 5, 4, 4)
            };
            tb.TextChanged += (s, e) => setVal(tb.Text);
            return tb;
        }

        private static decimal ClampDecimal(double value)
        {
            if (double.IsNaN(value) || double.IsInfinity(value)) return 0m;
            if (value > 1000000000.0) return 1000000000m;
            if (value < -1000000000.0) return -1000000000m;
            return (decimal)value;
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
