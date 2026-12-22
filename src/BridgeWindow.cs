using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    internal sealed class BridgeWindow : Form
    {
        private static readonly Color Ink = Color.FromArgb(20, 18, 16);
        private static readonly Color Panel = Color.FromArgb(34, 30, 24);
        private static readonly Color Field = Color.FromArgb(28, 25, 21);
        private static readonly Color Line = Color.FromArgb(68, 58, 46);
        private static readonly Color Paper = Color.FromArgb(230, 220, 200);
        private static readonly Color Muted = Color.FromArgb(154, 143, 122);
        private static readonly Color Blood = Color.FromArgb(168, 56, 46);
        private static readonly Color Chosen = Color.FromArgb(58, 42, 34);

        private readonly ComboBox language = new ComboBox {
            DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, Width = 145,
            AccessibleName = "Game language", BackColor = Panel, ForeColor = Paper
        };
        private readonly TextBox fork = new TextBox();
        private readonly TextBox version = new TextBox { Text = ForkInstall.DefaultStockVersion, Width = 88 };
        private readonly CheckBox includeLocal = new CheckBox {
            Text = "Local mods", AutoSize = true, Checked = true, FlatStyle = FlatStyle.Flat
        };
        private readonly CheckBox replaceNativeUi = new CheckBox {
            Text = "Replace fork UI", AutoSize = true, FlatStyle = FlatStyle.Flat
        };
        private readonly Label status = new Label {
            Dock = DockStyle.Fill, AutoEllipsis = true, TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(14, 0, 14, 0)
        };
        private readonly ToolTip tips = new ToolTip { AutoPopDelay = 12000 };
        private readonly TextBox details = new TextBox {
            Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, TabStop = false, BorderStyle = BorderStyle.None
        };
        private readonly DataGridView grid = new DataGridView {
            Dock = DockStyle.Fill, AllowUserToAddRows = false, AllowUserToDeleteRows = false, AllowUserToResizeRows = false,
            AutoGenerateColumns = false, RowHeadersVisible = false, SelectionMode = DataGridViewSelectionMode.FullRowSelect,
            MultiSelect = false, EditMode = DataGridViewEditMode.EditOnEnter, BorderStyle = BorderStyle.None
        };
        private readonly BridgeButton launch = new BridgeButton("Launch", true) { Width = 124 };
        private readonly BridgeButton load = new BridgeButton("Load mods", false) { Width = 118 };
        private readonly BridgeButton refresh = new BridgeButton("Refresh", false);
        private readonly BridgeButton restore = new BridgeButton("Restore", false);
        private readonly BridgeButton sort = new BridgeButton("Auto-sort", false) { Width = 110 };
        private readonly BridgeButton copyLogs = new BridgeButton("Copy logs", false) { Width = 120 };
        private readonly CheckBox profileMods = new CheckBox { Text = "Profile mods", AutoSize = true, ForeColor = Paper };
        private readonly BridgeButton viewProfile = new BridgeButton("View profile", false) { Width = 122 };
        private int profiledPid;
        private DateTime profileStarted;
        private string profiledRoot;
        private readonly Label dependencies = new Label {
            Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft, AutoEllipsis = true, ForeColor = Paper
        };
        private Catalog catalog;
        private readonly Dictionary<string, DataGridViewRow> modRows = new Dictionary<string, DataGridViewRow>(StringComparer.Ordinal);
        private bool updating;
        private readonly BridgeButton browse = new BridgeButton("Browse", false) { Width = 96 };
        private readonly PictureBox mark = new PictureBox { Size = new Size(64, 64), Location = new Point(18, 11), SizeMode = PictureBoxSizeMode.Zoom };
        private Timer reportTimer;
        private Process reportProcess;
        private CompatibilityReport lastLaunch;
        private string selectionRoot;
        private string[] selectionOrder = new string[0];
        private Icon windowIcon;
        private bool busy;
        private string busyMessage = "";

        internal BridgeWindow()
        {
            Text = ForkInstall.AppName;
            AutoScaleMode = AutoScaleMode.Dpi;
            StartPosition = FormStartPosition.CenterScreen;
            MinimumSize = new Size(880, 580);
            ClientSize = new Size(980, 660);
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Ink;
            ForeColor = Paper;
            DoubleBuffered = true;

            var header = new Panel { Dock = DockStyle.Top, Height = 86, BackColor = Color.FromArgb(28, 24, 20) };
            mark.BackColor = header.BackColor;
            header.Controls.Add(mark);
            header.Controls.Add(new Label {
                Text = "Workshop Bridge", AutoSize = true, Location = new Point(98, 16),
                Font = new Font("Segoe UI", 18f, FontStyle.Bold), ForeColor = Paper, BackColor = header.BackColor
            });
            header.Controls.Add(new Label {
                Text = "Steam Workshop, ZombieBuddy, and FJL mods for PZ: RE", AutoSize = true, Location = new Point(100, 50),
                ForeColor = Muted, BackColor = header.BackColor
            });
            language.Items.AddRange(StockTranslations.Names);
            language.SelectedIndex = 0;
            language.Location = new Point(0, 39);
            tips.SetToolTip(language, "Game and mod translations where available. Missing text stays in English. Save with Load mods or Launch.");
            var support = new Panel { Dock = DockStyle.Right, Width = 434, BackColor = header.BackColor };
            support.Controls.Add(new Label { Text = "Game language", AutoSize = true, Location = new Point(0, 17), ForeColor = Paper });
            support.Controls.Add(language);
            profileMods.Location = new Point(158, 10);
            tips.SetToolTip(profileMods, "Time Lua scripts, events and widgets on launch. Profiling adds overhead. Leave off for normal play.");
            support.Controls.Add(profileMods);
            viewProfile.Location = new Point(158, 37);
            viewProfile.Click += (sender, args) => ShowProfile();
            tips.SetToolTip(viewProfile, "Review the latest local timings, including the slowest gameplay frames. Updates every five seconds during play.");
            support.Controls.Add(viewProfile);
            copyLogs.Location = new Point(298, 26);
            copyLogs.Click += async (sender, args) => await CopyLogs();
            tips.SetToolTip(copyLogs, "Copy a compatibility report and review it before sharing. Nothing is uploaded.");
            support.Controls.Add(copyLogs);
            header.Controls.Add(support);
            var accent = new Panel { Dock = DockStyle.Top, Height = 3, BackColor = Blood };

            var body = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 5, Padding = new Padding(16, 14, 16, 10), BackColor = Ink };
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            body.RowStyles.Add(new RowStyle(SizeType.Absolute, 96));

            var path = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 3, Margin = new Padding(0, 0, 0, 10) };
            path.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 72));
            path.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            path.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            path.Controls.Add(Caption("PZ: RE"), 0, 0);
            path.Controls.Add(Wrap(fork), 1, 0);
            browse.Margin = new Padding(8, 0, 0, 0);
            browse.Click += async (sender, args) => await Browse();
            path.Controls.Add(browse, 2, 0);
            body.Controls.Add(path, 0, 0);

            var actions = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 9, Margin = new Padding(0, 0, 0, 4) };
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            actions.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 104));
            launch.Click += async (sender, args) => await PrepareSelection(true);
            load.Click += async (sender, args) => await PrepareSelection(false);
            refresh.Click += async (sender, args) => await RefreshList();
            restore.Click += async (sender, args) => await Restore();
            actions.Controls.Add(launch, 0, 0);
            actions.Controls.Add(load, 1, 0);
            actions.Controls.Add(refresh, 2, 0);
            actions.Controls.Add(restore, 3, 0);
            includeLocal.ForeColor = Paper;
            includeLocal.BackColor = Ink;
            includeLocal.Margin = new Padding(8, 8, 0, 0);
            actions.Controls.Add(includeLocal, 4, 0);
            replaceNativeUi.ForeColor = Paper;
            replaceNativeUi.BackColor = Ink;
            replaceNativeUi.Margin = new Padding(8, 8, 0, 0);
            actions.Controls.Add(replaceNativeUi, 5, 0);
            tips.SetToolTip(replaceNativeUi, "Use the selected mods' interface during gameplay and on the title and pause screens on deb8f98f7, 5ac21e1a8, f95f254a1, 8e26fe268, d4f04ee7b, a56fb6516, and 1b6561cfb. The fork interface returns when the mods have nothing to draw.");
            actions.Controls.Add(Caption("Stock"), 7, 0);
            version.Margin = new Padding(8, 2, 0, 0);
            actions.Controls.Add(Wrap(version), 8, 0);
            body.Controls.Add(actions, 0, 1);

            var orderBar = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 2, Margin = new Padding(0, 0, 0, 6) };
            orderBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            orderBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            orderBar.Controls.Add(dependencies, 0, 0);
            orderBar.Controls.Add(sort, 1, 0);
            sort.Click += (sender, args) => SortSelection();
            tips.SetToolTip(sort, "Order checked mods by requirements and load-before/load-after rules. Load mods or Launch saves the order.");
            body.Controls.Add(orderBar, 0, 2);

            StyleGrid();
            grid.Columns.Add(new DataGridViewCheckBoxColumn { HeaderText = "Use", Width = 52, SortMode = DataGridViewColumnSortMode.NotSortable });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Order", Width = 68, ReadOnly = true, ValueType = typeof(int) });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Mod", AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Compatibility", Width = 210, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Source", Width = 120, ReadOnly = true });
            grid.CurrentCellChanged += (sender, args) => ShowDetails();
            grid.CellValueChanged += (sender, args) =>
            {
                if (!updating && args.RowIndex >= 0 && args.ColumnIndex == 0)
                    Toggle(grid.Rows[args.RowIndex]);
            };
            grid.CurrentCellDirtyStateChanged += (sender, args) =>
            {
                if (grid.IsCurrentCellDirty)
                    grid.CommitEdit(DataGridViewDataErrorContexts.Commit);
            };
            body.Controls.Add(grid, 0, 3);
            var detailWrap = Wrap(details);
            detailWrap.Margin = new Padding(0, 10, 0, 0);
            body.Controls.Add(detailWrap, 0, 4);

            var statusBar = new Panel { Dock = DockStyle.Bottom, Height = 32, BackColor = Color.FromArgb(28, 24, 20) };
            status.ForeColor = Paper;
            status.BackColor = statusBar.BackColor;
            statusBar.Controls.Add(status);

            Controls.Add(body);
            Controls.Add(statusBar);
            Controls.Add(accent);
            Controls.Add(header);

            tips.SetToolTip(includeLocal, "Include Zomboid\\mods and local Workshop projects.");
            tips.SetToolTip(launch, "Save the checked mods and start PZ: RE with that selection.");
            tips.SetToolTip(load, "Save the checked mods. A new item bake can take up to 7 minutes, and crafting up to 4. A saved bake is reused.");
            details.Text = "Check the mods you want to use, then click Launch. Load mods saves the selection for later.";
            status.Text = "Looking for PZ: RE...";
            LoadArtwork();
            Shown += async (sender, args) => await RefreshList();
        }

        private void LoadArtwork()
        {
            try
            {
                using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Pzre.Mark"))
                {
                    if (stream != null)
                        using (Image image = Image.FromStream(stream))
                            mark.Image = new Bitmap(image);
                }
            }
            catch (ArgumentException) { }
            catch (IOException) { }
            try
            {
                windowIcon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
                if (windowIcon != null)
                    Icon = windowIcon;
            }
            catch (ArgumentException) { }
        }

        private void StyleGrid()
        {
            grid.BackgroundColor = Ink;
            grid.GridColor = Line;
            grid.EnableHeadersVisualStyles = false;
            grid.ColumnHeadersBorderStyle = DataGridViewHeaderBorderStyle.None;
            grid.CellBorderStyle = DataGridViewCellBorderStyle.SingleHorizontal;
            grid.ColumnHeadersHeight = 32;
            grid.ColumnHeadersHeightSizeMode = DataGridViewColumnHeadersHeightSizeMode.DisableResizing;
            grid.RowTemplate.Height = 28;
            grid.DefaultCellStyle.BackColor = Panel;
            grid.DefaultCellStyle.ForeColor = Paper;
            grid.DefaultCellStyle.SelectionBackColor = Chosen;
            grid.DefaultCellStyle.SelectionForeColor = Paper;
            grid.DefaultCellStyle.Padding = new Padding(4, 0, 0, 0);
            grid.AlternatingRowsDefaultCellStyle.BackColor = Field;
            grid.AlternatingRowsDefaultCellStyle.ForeColor = Paper;
            grid.AlternatingRowsDefaultCellStyle.SelectionBackColor = Chosen;
            grid.AlternatingRowsDefaultCellStyle.SelectionForeColor = Paper;
            grid.ColumnHeadersDefaultCellStyle.BackColor = Color.FromArgb(42, 36, 30);
            grid.ColumnHeadersDefaultCellStyle.ForeColor = Paper;
            grid.ColumnHeadersDefaultCellStyle.SelectionBackColor = Color.FromArgb(42, 36, 30);
            grid.ColumnHeadersDefaultCellStyle.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            grid.ColumnHeadersDefaultCellStyle.Padding = new Padding(4, 0, 0, 0);
            typeof(DataGridView).GetProperty("DoubleBuffered", BindingFlags.Instance | BindingFlags.NonPublic)
                .SetValue(grid, true, null);
        }

        private static Label Caption(string text)
        {
            return new Label {
                Text = text, AutoSize = true, Anchor = AnchorStyles.Left, ForeColor = Muted, BackColor = Ink, Margin = new Padding(0, 6, 8, 0)
            };
        }

        private static Panel Wrap(TextBox box)
        {
            var wrap = new Panel {
                Dock = DockStyle.Fill, Height = 32, MinimumSize = new Size(88, 32), Margin = new Padding(0),
                Padding = new Padding(1), BackColor = Line
            };
            var inner = new Panel { Dock = DockStyle.Fill, BackColor = Field };
            box.BorderStyle = BorderStyle.None;
            box.BackColor = Field;
            box.ForeColor = Paper;
            inner.Controls.Add(box);
            inner.Resize += (sender, args) =>
            {
                box.Left = 6;
                box.Width = Math.Max(20, inner.ClientSize.Width - 12);
                box.Top = Math.Max(0, (inner.ClientSize.Height - box.Height) / 2);
            };
            wrap.Controls.Add(inner);
            return wrap;
        }

        private async Task Browse()
        {
            string chosen;
            using (var picker = new FolderBrowserDialog {
                Description = "Select the PZ: RE folder containing pz.exe", SelectedPath = fork.Text, ShowNewFolderButton = false
            })
            {
                if (picker.ShowDialog(this) != DialogResult.OK)
                    return;
                chosen = picker.SelectedPath;
            }
            fork.Text = chosen;
            await RefreshList();
        }

        private async Task<string> FindFork()
        {
            string root = fork.Text.Trim();
            if (root.Length == 0)
            {
                root = await Task.Run(() => ForkInstall.Find());
                fork.Text = root;
            }
            return NormalizeRoot(root);
        }

        private static string NormalizeRoot(string root)
        {
            if (root.Length == 0) return root;
            var directory = new DirectoryInfo(root);
            return directory.Parent == null ? directory.FullName : directory.FullName.TrimEnd('\\', '/');
        }

        private void ShowDetails()
        {
            if (updating)
                return;
            var mod = grid.CurrentRow == null ? null : grid.CurrentRow.Tag as WorkshopMod;
            dependencies.Text = "Dependencies  " + (mod == null ? "Select a mod" : mod.Requires.Length == 0 ? "None" :
                string.Join(", ", mod.Requires.Select(id => DescribeDependency(mod, id))));
            tips.SetToolTip(dependencies, dependencies.Text);
            if (mod == null)
                return;
            details.Text = mod.Id + "  \u00b7  " + mod.ContentVersion + "  \u00b7  " + mod.Detail +
                (mod.RuntimeBlocker == null ? "" : Environment.NewLine + mod.RuntimeBlocker) +
                (mod.LoadModAfter.Length == 0 ? "" : Environment.NewLine + "Load after  " + string.Join(", ", mod.LoadModAfter)) +
                (mod.LoadModBefore.Length == 0 ? "" : Environment.NewLine + "Load before  " + string.Join(", ", mod.LoadModBefore)) +
                Environment.NewLine + mod.Folder;
        }

        private string DescribeDependency(WorkshopMod mod, string id)
        {
            DataGridViewRow row;
            if (Catalog.IsEmbedded(mod, id))
                return id + (id.Equals("ZombieBuddy", StringComparison.OrdinalIgnoreCase)
                    ? " (compatibility API via FJL)" : " (built in)");
            if (!modRows.TryGetValue(id, out row))
                return id + " (missing)";
            var required = (WorkshopMod)row.Tag;
            string name = required.Name == id ? id : required.Name + " [" + id + "]";
            return name + (row.Cells[0].ReadOnly ? " (blocked)" : Equals(row.Cells[0].Value, true) ? " (checked)" : " (available)");
        }

        private void Toggle(DataGridViewRow row)
        {
            var mod = row.Tag as WorkshopMod;
            if (mod == null || catalog == null)
                return;
            bool enable = Equals(row.Cells[0].Value, true);
            var requested = selectionOrder.Where(id => id != mod.Id).ToList();
            if (enable)
                requested.Add(mod.Id);
            var resolved = catalog.Resolve(requested, WorkshopMod.CanTryRuntime, true);
            var parent = enable ? null : resolved.FirstOrDefault(m => m.Requires.Contains(mod.Id) && !Catalog.IsEmbedded(m, mod.Id));
            if (parent != null)
            {
                SetStatus(parent.Name + " requires " + mod.Name + ". Uncheck " + parent.Name + " first.");
                UpdateChecks(selectionOrder);
                return;
            }
            string[] order = resolved.Select(m => m.Id).ToArray();
            string[] added = order.Except(requested).ToArray();
            UpdateChecks(order);
            SetStatus(order.Length + " checked." + (added.Length == 0 ? "" : " Also selected " + string.Join(", ", added) + "."));
        }

        private void UpdateChecks(string[] order)
        {
            updating = true;
            try
            {
                selectionOrder = order;
                var ranks = order.Select((id, i) => new { Id = id, Rank = i + 1 }).ToDictionary(x => x.Id, x => x.Rank);
                foreach (var entry in modRows)
                {
                    int rank;
                    bool use = ranks.TryGetValue(entry.Key, out rank);
                    if (!Equals(entry.Value.Cells[0].Value, use))
                        entry.Value.Cells[0].Value = use;
                    entry.Value.Cells[1].Value = use ? (object)rank : null;
                }
                sort.Enabled = !busy && order.Length > 0;
            }
            finally { updating = false; }
            ShowDetails();
        }

        private void SortSelection()
        {
            grid.EndEdit();
            if (busy || catalog == null || selectionOrder.Length == 0)
                return;
            var conflicts = new List<string>();
            var order = ModOrder.Sort(catalog, selectionOrder, conflicts);
            Fill(catalog, order, selectionRoot, true);
            SetStatus("Sorted " + order.Length + " mods. " + (conflicts.Count == 0 ?
                "Load mods or Launch saves this order." : conflicts[0]));
            if (conflicts.Count != 0)
                tips.SetToolTip(status, string.Join(Environment.NewLine, conflicts));
        }

        private async Task PrepareSelection(bool start)
        {
            grid.EndEdit();
            await Work("Reading Workshop and local mods...", async () =>
            {
                string root = await FindFork();
                if (root.Length == 0)
                    throw new InvalidOperationException("PZ: RE was not found. Browse to the folder that contains pz.exe.");
                var installation = new ForkInstall(root);
                var runtime = new ForkRuntime(installation);
                string[] ids = CurrentSelection(root) ?? await Task.Run(() => runtime.SelectedMods());
                Catalog catalog = await Scan();
                SetStatus("Preparing " + ids.Length + " selected mod(s). New asset bakes can take several minutes.");
                byte[] profile = null;
                bool useModUi = replaceNativeUi.Checked;
                string locale = StockTranslations.Codes[language.SelectedIndex];
                string bake = await Task.Run(() =>
                {
                    runtime.Install();
                    installation.Install();
                    return runtime.Configure(catalog, ids, new string[0], new string[0], null, out profile, useModUi, locale);
                });
                Fill(catalog, ids, root);
                tips.SetToolTip(status, string.Join(Environment.NewLine,
                    new[] { bake }.Concat(catalog.Warnings.Take(8)).Where(message => !string.IsNullOrWhiteSpace(message))));
                if (!start)
                    return "Saved " + ids.Length + " selected mod(s)." + (bake == null ? "" : " " + bake);
                StopWatchingReport();
                bool profiling = profileMods.Checked;
                Process game = await Task.Run(() => runtime.Launch(profile, true, profiling));
                if (profiling)
                {
                    profiledPid = game.Id;
                    profiledRoot = root;
                    profileStarted = game.StartTime.ToUniversalTime();
                }
                WatchReport(root, game);
                return "Started PZ: RE. Waiting for the runtime startup report.";
            }, start);
        }

        private Task<Catalog> Scan()
        {
            string target = version.Text.Trim();
            bool local = includeLocal.Checked;
            return Task.Run(() => Catalog.Scan(target, null, new string[0],
                local ? ForkInstall.LocalModFolders() : new string[0]));
        }

        private string[] CurrentSelection(string root)
        {
            if (!string.Equals(selectionRoot, root, StringComparison.OrdinalIgnoreCase))
                return null;
            return selectionOrder;
        }

        private CompatibilityReport CurrentReport(string root)
        {
            string[] ids = CurrentSelection(root);
            return new CompatibilityReport(root, version.Text.Trim(), includeLocal.Checked, replaceNativeUi.Checked,
                ids == null ? null : catalog, ids ?? new string[0], StockTranslations.Codes[language.SelectedIndex]);
        }

        // Invalid path input can itself be the launch error the user wants to report.
        private string ReportRoot()
        {
            try { return NormalizeRoot(fork.Text.Trim()); }
            catch (ArgumentException) { return ""; }
            catch (NotSupportedException) { return ""; }
            catch (IOException) { return ""; }
            catch (System.Security.SecurityException) { return ""; }
        }

        private Task<string> BuildReport()
        {
            string root = ReportRoot();
            var report = lastLaunch != null && lastLaunch.Matches(root) ? lastLaunch : CurrentReport(root);
            return Task.Run(() => report.Build());
        }

        private async Task CopyLogs()
        {
            copyLogs.Enabled = false;
            try
            {
                string root = ReportRoot();
                string report = await BuildReport();
                if (IsDisposed) return;
                bool copied = false;
                try
                {
                    Clipboard.SetText(report, TextDataFormat.UnicodeText);
                    copied = true;
                }
                catch (System.Runtime.InteropServices.ExternalException) { }
                using (var dialog = ReportWindow(report, root, copied))
                    dialog.ShowDialog(this);
            }
            catch (Exception error)
            {
                MessageBox.Show(this, error.Message, "Could not copy logs", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
            finally
            {
                if (!IsDisposed) copyLogs.Enabled = !busy;
            }
        }

        private void ShowProfile()
        {
            string root = ReportRoot();
            string path = Path.Combine(root, "workshop-bridge", "runtime", "mod-profile.txt");
            bool current = string.Equals(root, profiledRoot, StringComparison.OrdinalIgnoreCase);
            string text = root.Length == 0 ? null : ReadReport(path, current ? profileStarted : DateTime.MinValue.AddDays(1));
            if (string.IsNullOrEmpty(text) || (current && !text.StartsWith("Workshop Bridge  |  Lua mod profiler  |  PID " +
                    profiledPid + "\r\n", StringComparison.Ordinal)))
            {
                MessageBox.Show(this, "Check Profile mods and click Launch. The first report appears after mod startup. " +
                    "Play for at least five seconds for frame timings.", "Lua mod profiler");
                return;
            }
            using (var dialog = ReportWindow(text, root, false, true))
                dialog.ShowDialog(this);
        }

        private Form ReportWindow(string report, string root, bool copied, bool profiling = false)
        {
            var dialog = new Form {
                Text = profiling ? "Lua mod profiler" : "Mod compatibility report", BackColor = Ink, ForeColor = Paper, Font = Font,
                StartPosition = FormStartPosition.CenterParent, MinimizeBox = false, ShowInTaskbar = false,
                ClientSize = new Size(740, 480), MinimumSize = new Size(560, 360), Padding = new Padding(16)
            };
            var heading = new Label {
                Dock = DockStyle.Top, Height = 30, Font = new Font("Segoe UI", 12, FontStyle.Bold),
                Text = copied ? "Report copied to clipboard" : "Clipboard busy. Press Ctrl+A, then Ctrl+C to copy."
            };
            var notice = new Label {
                Dock = DockStyle.Top, Height = 60,
                Text = "Nothing has been uploaded. Check for personal details before pasting into a public GitHub issue. " +
                    "Tell us what happened, how to reproduce it and whether you started a new world or loaded a save."
            };
            var preview = new TextBox {
                Text = report, ReadOnly = true, Multiline = true, Dock = DockStyle.Fill, ScrollBars = ScrollBars.Vertical,
                BackColor = Field, ForeColor = Paper, BorderStyle = BorderStyle.None, Font = new Font("Consolas", 10)
            };
            var buttons = new FlowLayoutPanel {
                Dock = DockStyle.Bottom, Height = 48, Padding = new Padding(0, 14, 0, 0), FlowDirection = FlowDirection.RightToLeft
            };
            var close = new BridgeButton("Close", false) { DialogResult = DialogResult.Cancel, Margin = Padding.Empty };
            buttons.Controls.Add(close);
            if (profiling)
            {
                dialog.Width = Math.Min(1150, Screen.FromControl(this).WorkingArea.Width);
                heading.Text = "Latest profiled launch";
                notice.Text = "Reopen for a fresh snapshot. Profiling adds overhead. Only timed Lua calls are attributed to mods. " +
                    "Review mod IDs and filenames before sharing. Nothing is uploaded.";
                preview.WordWrap = false;
                preview.ScrollBars = ScrollBars.Both;
                var copy = new BridgeButton("Copy profile", true) { Width = 142 };
                copy.Click += (sender, args) =>
                {
                    try
                    {
                        Clipboard.SetText(preview.Text, TextDataFormat.UnicodeText);
                        heading.Text = "Profile copied to clipboard";
                    }
                    catch (System.Runtime.InteropServices.ExternalException)
                    {
                        heading.Text = "Clipboard busy. Press Ctrl+A, then Ctrl+C to copy.";
                        preview.Focus();
                    }
                };
                buttons.Controls.Add(copy);
            }
            else
            {
                var issue = new BridgeButton("Report on GitHub", true) { Width = 164 };
                issue.Click += (sender, args) => OpenReportTarget(dialog, "https://github.com/FadedMods/pzre-workshop-bridge/issues/new");
                buttons.Controls.Add(issue);
            }
            string folder = root.Length == 0 ? "" : Path.Combine(root, "workshop-bridge", "runtime");
            if (Directory.Exists(folder))
            {
                var open = new BridgeButton("Open log folder", false) { Width = 148 };
                open.Click += (sender, args) => OpenReportTarget(dialog, folder);
                buttons.Controls.Add(open);
            }
            dialog.CancelButton = close;
            dialog.Controls.Add(Wrap(preview));
            dialog.Controls.Add(buttons);
            dialog.Controls.Add(notice);
            dialog.Controls.Add(heading);
            dialog.Shown += (sender, args) =>
            {
                preview.Focus();
                preview.Select(0, copied || profiling ? 0 : preview.TextLength);
            };
            return dialog;
        }

        private static void OpenReportTarget(Form dialog, string target)
        {
            try
            {
                using (Process.Start(new ProcessStartInfo(target) { UseShellExecute = true })) { }
            }
            catch (System.ComponentModel.Win32Exception error)
            {
                MessageBox.Show(dialog, error.Message + Environment.NewLine + target, "Could not open link or folder");
            }
        }

        private void WatchReport(string root, Process game)
        {
            reportProcess = game;
            var launchLog = lastLaunch = CurrentReport(root);
            launchLog.Start(game);
            string session = "session\t" + game.Id + "\t";
            DateTime started = game.StartTime.ToUniversalTime();
            string report = Path.Combine(root, "workshop-bridge", "runtime", "loaded.tsv");
            bool ready = false;
            reportTimer = new Timer { Interval = 500 };
            reportTimer.Tick += (sender, args) =>
            {
                string text = ready ? null : ReadReport(report, started);
                if (text != null && text.StartsWith(session, StringComparison.Ordinal) &&
                    text.IndexOf("\ndone\t", StringComparison.Ordinal) >= 0)
                {
                    ready = true;
                    ShowReport(text);
                    launchLog.Record(status.Text);
                    reportTimer.Interval = 2000;
                }
                if (game.HasExited)
                {
                    string outcome = (ready ? "PZ: RE exited." : "PZ: RE exited before reporting mod startup.") +
                        " Exit code " + game.ExitCode + ".";
                    launchLog.Record(outcome);
                    if (!ready || game.ExitCode != 0)
                        status.Text = outcome + " Click Copy logs for details.";
                    StopWatchingReport();
                }
            };
            reportTimer.Start();
        }

        private void StopWatchingReport()
        {
            if (reportTimer != null)
            {
                reportTimer.Dispose();
                reportTimer = null;
            }
            if (reportProcess != null)
            {
                reportProcess.Dispose();
                reportProcess = null;
            }
        }

        private static string ReadReport(string path, DateTime started)
        {
            try
            {
                if (!File.Exists(path) || File.GetLastWriteTimeUtc(path) < started.AddSeconds(-1))
                    return null;
                using (var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(stream))
                    return reader.ReadToEnd();
            }
            catch (IOException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
        }

        private void ShowReport(string text)
        {
            int luaOk = 0;
            int luaFail = 0;
            int javaOk = 0;
            int javaFail = 0;
            int javaSkipped = 0;
            int runtimeErrors = 0;
            var problems = new List<string>();
            var files = new List<string>();
            foreach (string raw in text.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                string[] part = raw.Split('\t');
                if (part.Length < 3)
                    continue;
                bool ok = part[2] == "ok";
                string description = part.Length > 3 && part[3].Length > 0 ? part[3] : "failed";
                if (part[0] == "lua")
                {
                    bool dispatch = part[1].StartsWith("On", StringComparison.Ordinal) && part[1].IndexOf(" (", StringComparison.Ordinal) >= 0;
                    if (!dispatch)
                    {
                        if (ok)
                            luaOk++;
                        else
                            luaFail++;
                    }
                    else if (!ok)
                        luaFail++;
                    if (!ok && problems.Count < 8)
                        problems.Add(part[1] + " - " + description);
                }
                else if (part[0] == "file")
                {
                    if (part[1].IndexOf("items.txt", StringComparison.OrdinalIgnoreCase) >= 0)
                        files.Add("The game opened the baked item list.");
                    else if (files.Count < 8)
                        files.Add(part[1]);
                }
                else if (part[0] == "java")
                {
                    if (ok)
                        javaOk++;
                    else
                    {
                        javaFail++;
                        string name = Path.IsPathRooted(part[1]) ? Path.GetFileName(part[1]) : part[1];
                        problems.Add(name + " - " + description);
                    }
                }
                else if (part[0] == "java-skip")
                {
                    javaSkipped++;
                    problems.Add(part[1] + " - " + description);
                }
                else if (part[0] == "runtime" && !ok)
                {
                    runtimeErrors++;
                    problems.Add(part[1] + " - " + description);
                }
            }
            int failures = luaFail + javaFail + runtimeErrors;
            status.Text = luaOk + " Lua script(s) and " + javaOk + " Java plugin(s) started." +
                (failures == 0 ? "" : " " + failures + " startup error(s).") +
                (javaSkipped == 0 ? "" : " " + javaSkipped + " Java archive(s) skipped.");
            details.Text = files.Count + problems.Count == 0 ? "The fork reported a clean mod startup." :
                string.Join(Environment.NewLine, files.Concat(problems));
        }

        private async Task RefreshList()
        {
            grid.EndEdit();
            await Work("Reading Workshop and local mods...", async () =>
            {
                string root = await FindFork();
                string[] selected = CurrentSelection(root);
                if (selected == null)
                {
                    if (root.Length == 0)
                    {
                        selected = new string[0];
                        replaceNativeUi.Checked = false;
                    }
                    else
                    {
                        var runtime = new ForkRuntime(new ForkInstall(root));
                        selected = await Task.Run(() => runtime.SelectedMods());
                        replaceNativeUi.Checked = await Task.Run(() => runtime.SelectedModUi());
                        language.SelectedIndex = Array.IndexOf(StockTranslations.Codes, await Task.Run(() => runtime.SelectedLanguage()));
                    }
                }
                Catalog catalog = await Scan();
                Fill(catalog, selected, root);
                if (root.Length == 0)
                    return catalog.Mods.Count + " mods found. Browse to the folder that contains pz.exe.";
                return catalog.Mods.Count + " mods found." + (catalog.Warnings.Count == 0 ? "" : " " + catalog.Warnings.Count + " scan warning(s).");
            });
        }

        private void Fill(Catalog catalog, string[] selected, string root, bool ordered = false)
        {
            this.catalog = catalog;
            var available = new HashSet<string>(catalog.Mods.Where(m => WorkshopMod.CanTryRuntime(m) && m.RuntimeBlocker == null).Select(m => m.Id));
            var resolved = catalog.Resolve(selected.Where(available.Contains), WorkshopMod.CanTryRuntime, true);
            var missing = selected.Where(id => !available.Contains(id)).ToArray();
            updating = true;
            modRows.Clear();
            grid.Rows.Clear();
            foreach (var mod in ordered ? resolved.Concat(catalog.Mods.Except(resolved)) : catalog.Mods)
            {
                bool allowed = available.Contains(mod.Id);
                string compatibility = mod.RuntimeBlocker == null ? mod.Status : "Dependency blocked";
                int index = grid.Rows.Add(false, null, mod.Name, compatibility,
                    mod.WorkshopId ?? (mod.WorkshopDraft ? "Workshop draft" : "Local"));
                var row = grid.Rows[index];
                modRows.Add(mod.Id, row);
                row.Tag = mod;
                row.Cells[0].ReadOnly = !allowed;
                if (!allowed)
                {
                    row.Cells[0].Style.ForeColor = Muted;
                    row.DefaultCellStyle.ForeColor = Muted;
                    row.DefaultCellStyle.SelectionForeColor = Muted;
                }
            }
            if (grid.Rows.Count > 0)
                grid.Rows[0].Selected = true;
            selectionRoot = root;
            UpdateChecks(resolved.Select(m => m.Id).ToArray());
            if (missing.Length > 0)
                details.Text = "Selection unavailable with these scan settings. " + string.Join(", ", missing);
            tips.SetToolTip(status, string.Join(Environment.NewLine, catalog.Warnings.Take(8)));
        }

        private async Task Restore()
        {
            await Work("Clearing the runtime profile...", async () =>
            {
                StopWatchingReport();
                string root = await FindFork();
                string result = await Task.Run(() =>
                {
                    new ForkRuntime(new ForkInstall(root)).ClearProfile();
                    return "Cleared the runtime profile. The game will start without these mods.";
                });
                Fill(await Scan(), new string[0], root);
                return result;
            });
        }

        private void SetStatus(string text)
        {
            busyMessage = text;
            if (IsDisposed)
                return;
            if (InvokeRequired)
            {
                BeginInvoke(new Action(() => status.Text = text));
                return;
            }
            status.Text = text;
        }

        private async Task Work(string message, Func<Task<string>> action, bool launching = false)
        {
            if (busy)
            {
                status.Text = busyMessage + " Still working.";
                return;
            }
            busy = true;
            SetStatus(message);
            SetBusy(true);
            try
            {
                status.Text = await action();
            }
            catch (Exception error)
            {
                status.Text = error.Message;
                details.Text = error.Message;
                if (launching)
                {
                    lastLaunch = CurrentReport(ReportRoot());
                    lastLaunch.Record("Launch failed - " + error.Message);
                }
            }
            finally
            {
                SetBusy(false);
                busy = false;
            }
        }

        private void SetBusy(bool value)
        {
            launch.Enabled = !value;
            load.Enabled = !value;
            refresh.Enabled = !value;
            restore.Enabled = !value;
            sort.Enabled = !value && selectionOrder.Length > 0;
            browse.Enabled = !value;
            language.Enabled = !value;
            copyLogs.Enabled = !value;
            profileMods.Enabled = !value;
            viewProfile.Enabled = !value;
            includeLocal.Enabled = !value;
            replaceNativeUi.Enabled = !value;
            version.Enabled = !value;
            fork.ReadOnly = value;
            grid.Enabled = !value;
            UseWaitCursor = value;
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                tips.Dispose();
                StopWatchingReport();
            }
            base.Dispose(disposing);
            if (disposing && windowIcon != null)
                windowIcon.Dispose();
        }

        private sealed class BridgeButton : Button
        {
            private readonly bool primary;

            internal BridgeButton(string text, bool primary)
            {
                this.primary = primary;
                Text = text;
                Height = 34;
                Width = 104;
                FlatStyle = FlatStyle.Flat;
                FlatAppearance.BorderSize = primary ? 0 : 1;
                FlatAppearance.BorderColor = Color.FromArgb(92, 74, 58);
                Cursor = Cursors.Hand;
                Margin = new Padding(0, 0, 8, 0);
                UseVisualStyleBackColor = false;
                Font = new Font("Segoe UI", 9.5f, primary ? FontStyle.Bold : FontStyle.Regular);
                PaintFace(true);
            }

            protected override void OnMouseEnter(EventArgs e)
            {
                base.OnMouseEnter(e);
                if (Enabled)
                    BackColor = primary ? Color.FromArgb(196, 74, 60) : Color.FromArgb(54, 48, 40);
            }

            protected override void OnMouseLeave(EventArgs e)
            {
                base.OnMouseLeave(e);
                PaintFace(Enabled);
            }

            protected override void OnEnabledChanged(EventArgs e)
            {
                base.OnEnabledChanged(e);
                PaintFace(Enabled);
            }

            private void PaintFace(bool enabled)
            {
                ForeColor = enabled ? Color.FromArgb(244, 239, 228) : Muted;
                BackColor = !enabled ? Color.FromArgb(36, 32, 28) : primary ? Blood : Color.FromArgb(42, 38, 31);
            }
        }
    }
}
