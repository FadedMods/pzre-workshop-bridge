using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    internal sealed partial class BridgeWindow : Form
    {
        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        // PZ:RE Main Menu palette: obsidian void, bone-white typography, blood-crimson accent.
        private static readonly Color Ink = Color.FromArgb(11, 12, 14);
        private static readonly Color Panel = Color.FromArgb(19, 21, 26);
        private static readonly Color Field = Color.FromArgb(15, 17, 22);
        private static readonly Color Line = Color.FromArgb(39, 44, 54);
        private static readonly Color ControlEdge = Color.FromArgb(61, 69, 84);
        private static readonly Color Paper = Color.FromArgb(242, 239, 233);
        private static readonly Color Muted = Color.FromArgb(157, 165, 178);
        private static readonly Color Accent = Color.FromArgb(200, 35, 44);
        private static readonly Color AccentBright = Color.FromArgb(224, 50, 59);
        private static readonly Color AccentPressed = Color.FromArgb(150, 22, 29);
        private static readonly Color Warning = Color.FromArgb(232, 168, 73);
        private static readonly Color Chosen = Color.FromArgb(46, 20, 24);
        private static readonly Color Raised = Color.FromArgb(28, 32, 40);
        private static readonly Color RaisedHover = Color.FromArgb(39, 45, 56);

        private readonly TextBox search = new TextBox { AccessibleName = "Search by mod name, ID or source" };
        private readonly CheckBox selectedOnly = new BridgeCheckBox { Text = "Selected only", AutoSize = true };
        private readonly Label count = new Label {
            ForeColor = Accent, AutoSize = true, Anchor = AnchorStyles.Left, Font = new Font("Segoe UI", 10, FontStyle.Bold)
        };
        private readonly ComboBox language = new ComboBox {
            DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, Width = 145,
            AccessibleName = "Game language", BackColor = Panel, ForeColor = Paper
        };
        private readonly TextBox fork = new TextBox();
        private readonly TextBox version = new TextBox { Text = ForkInstall.DefaultStockVersion, Width = 88 };
        private readonly CheckBox includeLocal = new BridgeCheckBox {
            Text = "Local mods", AutoSize = true, Checked = true
        };
        private readonly CheckBox replaceNativeUi = new BridgeCheckBox {
            Text = "Replace fork UI", AutoSize = true
        };
        private readonly CheckBox classicVanillaUi = new BridgeCheckBox {
            Text = "Classic PZ UI", AutoSize = true
        };
        private readonly CheckBox safeVulkan = new BridgeCheckBox {
            Text = "Safe Vulkan", AutoSize = true
        };
        private readonly CheckBox olderGpu = new BridgeCheckBox {
            Text = "Older Intel GPU", AutoSize = true
        };
        private readonly CheckBox devDebug = new BridgeCheckBox {
            Text = "Dev debug", AutoSize = true
        };
        private readonly Label status = new Label {
            Dock = DockStyle.Fill, AutoEllipsis = true, TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(14, 0, 14, 0)
        };
        private readonly Panel bakeProgressHost = new Panel {
            Dock = DockStyle.Right, Width = 236, Padding = new Padding(8, 9, 14, 9), Visible = false
        };
        private readonly BridgeProgressBar bakeProgressBar = new BridgeProgressBar {
            Dock = DockStyle.Fill
        };
        private Action<string, double?> bakeProgressHandler;
        private readonly ToolTip tips = new ToolTip { AutoPopDelay = 12000 };
        private readonly TextBox details = new TextBox {
            Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, TabStop = false, BorderStyle = BorderStyle.None
        };
        private readonly DataGridView grid = new DataGridView {
            Dock = DockStyle.Fill, AllowUserToAddRows = false, AllowUserToDeleteRows = false, AllowUserToResizeRows = false,
            AutoGenerateColumns = false, RowHeadersVisible = false, SelectionMode = DataGridViewSelectionMode.FullRowSelect,
            MultiSelect = false, EditMode = DataGridViewEditMode.EditOnEnter, BorderStyle = BorderStyle.None
        };
        private readonly BridgeButton launch = new BridgeButton("Launch PZ:RE", true) { Width = 148 };
        private readonly BridgeButton load = new BridgeButton("Load mods", false) { Width = 118 };
        private readonly BridgeButton refresh = new BridgeButton("Refresh", false);
        private readonly BridgeButton restore = new BridgeButton("Restore", false);
        private readonly BridgeButton sort = new BridgeButton("Auto-sort", false) { Width = 110 };
        private readonly BridgeButton copyLogs = new BridgeButton("Copy logs", false) { Width = 120 };
        private readonly ComboBox presetBox = new ComboBox {
            DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, Width = 190,
            AccessibleName = "Saved mod presets", BackColor = Field, ForeColor = Paper
        };
        private readonly BridgeButton savePreset = new BridgeButton("Save preset", false) { Width = 104 };
        private readonly BridgeButton deletePreset = new BridgeButton("Delete", false) { Width = 74 };
        private readonly BridgeButton exportList = new BridgeButton("Export list", false) { Width = 96 };
        private readonly BridgeButton importList = new BridgeButton("Import list", false) { Width = 96 };
        private readonly BridgeButton sandboxBtn = new BridgeButton("Sandbox options", false) { Width = 142 };
        private readonly CheckBox profileMods = new BridgeCheckBox { Text = "Profile mods", AutoSize = true, ForeColor = Paper };
        private readonly BridgeButton forceTry = new BridgeButton("Force try", false) { Width = 96 };
        private readonly HashSet<string> forced = new HashSet<string>(StringComparer.Ordinal);

        private readonly MapOverlapPanel mapOverlapPanel = new MapOverlapPanel { Visible = false };
        private readonly Button tabModsBtn = new Button {
            Text = "Mods", FlatStyle = FlatStyle.Flat, Width = 110, Dock = DockStyle.Left,
            BackColor = Color.FromArgb(19, 21, 26), ForeColor = Paper, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold),
            Cursor = Cursors.Hand
        };
        private readonly Button tabMapsBtn = new Button {
            Text = "Map Overlaps", FlatStyle = FlatStyle.Flat, Width = 156, Dock = DockStyle.Left,
            BackColor = Color.FromArgb(19, 21, 26), ForeColor = Muted, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold),
            Cursor = Cursors.Hand
        };
        private Panel modsBodyPanel;
        private bool showingMapsTab;
        private TableLayoutPanel supportPanel;
        private readonly List<TableLayoutPanel> toolbars = new List<TableLayoutPanel>();
        private Size designedMinimum;
        private float[] designedSupport;

        private bool TryMod(WorkshopMod mod) { return WorkshopMod.CanTryRuntime(mod) || forced.Contains(mod.Id); }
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
        private readonly PictureBox mark = new PictureBox { Size = new Size(58, 58), Location = new Point(20, 16), SizeMode = PictureBoxSizeMode.Zoom };
        private Timer reportTimer;
        private Process reportProcess;
        private CompatibilityReport lastLaunch;
        private string selectionRoot;
        private string[] selectionOrder = new string[0];
        private Icon windowIcon;
        private bool busy;
        private string busyMessage = "";

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try
            {
                int dark = 1;
                DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int));
            }
            catch { }
        }

        internal BridgeWindow()
        {
            Text = ForkInstall.AppName;
            AutoScaleMode = AutoScaleMode.Dpi;
            StartPosition = FormStartPosition.CenterScreen;
            MinimumSize = new Size(960, 644);
            ClientSize = new Size(1220, 720);
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Ink;
            ForeColor = Paper;
            DoubleBuffered = true;

            var header = new Panel { Dock = DockStyle.Top, Height = 106, BackColor = Panel, TabIndex = 0 };
            header.Paint += (sender, args) =>
            {
                var r = header.ClientRectangle;
                if (r.Width <= 0 || r.Height <= 0) return;
                using (var brush = new LinearGradientBrush(r, Color.FromArgb(26, 29, 36), Color.FromArgb(15, 17, 21), LinearGradientMode.Vertical))
                    args.Graphics.FillRectangle(brush, r);
                using (var topLine = new SolidBrush(Color.FromArgb(44, 50, 62)))
                    args.Graphics.FillRectangle(topLine, 0, 0, r.Width, 1);
            };
            mark.BackColor = Color.Transparent;
            header.Controls.Add(mark);

            var brandCol = new TableLayoutPanel {
                Location = new Point(92, 10), AutoSize = true, ColumnCount = 1, RowCount = 3,
                BackColor = Color.Transparent, Margin = Padding.Empty, Padding = Padding.Empty
            };
            brandCol.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            brandCol.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            brandCol.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            var brandFlow = new FlowLayoutPanel {
                AutoSize = true, WrapContents = false, BackColor = Color.Transparent,
                Margin = Padding.Empty, Padding = Padding.Empty
            };
            var titlePz = new Label {
                Text = "PROJECT ZOMBOID", AutoSize = true, Margin = Padding.Empty, Padding = Padding.Empty,
                Font = new Font("Segoe UI", 17f, FontStyle.Bold), ForeColor = Paper, BackColor = Color.Transparent
            };
            var titleRe = new Label {
                Text = " : RE", AutoSize = true, Margin = Padding.Empty, Padding = Padding.Empty,
                Font = new Font("Segoe UI", 17f, FontStyle.Bold), ForeColor = AccentBright, BackColor = Color.Transparent
            };
            brandFlow.Controls.Add(titlePz);
            brandFlow.Controls.Add(titleRe);
            var subtitle = new Label {
                Text = "WORKSHOP MOD BRIDGE  \u00b7  STEAM WORKSHOP & LOCAL MODS", AutoSize = true, UseMnemonic = false,
                Margin = new Padding(2, 1, 0, 0), Padding = Padding.Empty,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold), ForeColor = Muted, BackColor = Color.Transparent
            };
            var fadedRow = new FlowLayoutPanel {
                AutoSize = true, WrapContents = false, BackColor = Color.Transparent,
                Margin = new Padding(0, 5, 0, 0), Padding = Padding.Empty
            };
            var fadedLink = new LinkLabel {
                Text = "FadedMods.com", AutoSize = true, Margin = new Padding(0, 4, 12, 0),
                Font = new Font("Segoe UI", 8.8f, FontStyle.Bold), BackColor = Color.Transparent,
                LinkColor = Color.FromArgb(196, 181, 253), ActiveLinkColor = Color.FromArgb(237, 233, 254),
                VisitedLinkColor = Color.FromArgb(196, 181, 253), LinkBehavior = LinkBehavior.HoverUnderline
            };
            fadedLink.LinkClicked += (sender, args) => OpenReportTarget(this, "https://fadedmods.com");
            tips.SetToolTip(fadedLink, "Visit FadedMods.com for mods, updates, and guides.");

            var installerBtn = new Button {
                Text = "Faded Mod Installer", AutoSize = true, Height = 24,
                FlatStyle = FlatStyle.Flat, Cursor = Cursors.Hand,
                Font = new Font("Segoe UI", 8.2f, FontStyle.Bold),
                BackColor = Color.FromArgb(124, 58, 237), ForeColor = Color.White,
                Padding = new Padding(8, 0, 8, 0), Margin = Padding.Empty
            };
            installerBtn.FlatAppearance.BorderSize = 1;
            installerBtn.FlatAppearance.BorderColor = Color.FromArgb(167, 139, 250);
            installerBtn.FlatAppearance.MouseOverBackColor = Color.FromArgb(139, 92, 246);
            installerBtn.FlatAppearance.MouseDownBackColor = Color.FromArgb(109, 40, 217);
            installerBtn.Click += async (sender, args) => await InstallFadedModInstaller(installerBtn);
            tips.SetToolTip(installerBtn, "Download and launch the Faded Local Mod Installer.");

            fadedRow.Controls.Add(fadedLink);
            fadedRow.Controls.Add(installerBtn);

            brandCol.Controls.Add(brandFlow, 0, 0);
            brandCol.Controls.Add(subtitle, 0, 1);
            brandCol.Controls.Add(fadedRow, 0, 2);
            header.Controls.Add(brandCol);

            language.Items.AddRange(StockTranslations.Names);
            language.SelectedIndex = 0;
            language.BackColor = Field;
            language.ForeColor = Paper;
            language.DrawMode = DrawMode.OwnerDrawFixed;
            language.ItemHeight = 22;
            language.DrawItem += (sender, args) =>
            {
                if (args.Index < 0) return;
                bool sel = (args.State & DrawItemState.Selected) != 0;
                using (var bg = new SolidBrush(sel ? Chosen : Field))
                    args.Graphics.FillRectangle(bg, args.Bounds);
                string text = language.Items[args.Index].ToString();
                TextRenderer.DrawText(args.Graphics, text, language.Font,
                    new Rectangle(args.Bounds.Left + 6, args.Bounds.Top, args.Bounds.Width - 6, args.Bounds.Height),
                    Paper, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            };
            selectedOnly.ForeColor = Paper;
            includeLocal.ForeColor = Paper;
            replaceNativeUi.ForeColor = Paper;
            classicVanillaUi.ForeColor = Paper;
            safeVulkan.ForeColor = Paper;
            olderGpu.ForeColor = Paper;
            devDebug.ForeColor = Paper;
            tips.SetToolTip(language, "Language for this window, the game and mods, where translations are available. Missing text stays in English. Load mods or Launch saves it for the game.");

            var support = new TableLayoutPanel {
                Dock = DockStyle.Right, Width = 448, BackColor = Color.Transparent,
                ColumnCount = 3, RowCount = 2, Padding = new Padding(0, 14, 18, 12)
            };
            support.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 158));
            support.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 142));
            support.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 130));
            support.RowStyles.Add(new RowStyle(SizeType.Absolute, 26));
            support.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            support.Controls.Add(new Label {
                Text = "LANGUAGE", AutoSize = true, Anchor = AnchorStyles.Left | AnchorStyles.Bottom,
                Font = new Font("Segoe UI", 7.8f, FontStyle.Bold), ForeColor = Muted, BackColor = Color.Transparent, Margin = new Padding(0, 0, 0, 2)
            }, 0, 0);
            profileMods.Anchor = AnchorStyles.Left | AnchorStyles.Bottom;
            profileMods.BackColor = Color.Transparent;
            profileMods.Margin = new Padding(4, 0, 0, 1);
            tips.SetToolTip(profileMods, "Time Lua scripts, events and widgets on launch. Profiling adds overhead. Leave off for normal play.");
            support.Controls.Add(profileMods, 1, 0);
            support.SetColumnSpan(profileMods, 2);

            language.Anchor = AnchorStyles.Left;
            language.Margin = new Padding(0, 4, 8, 0);
            support.Controls.Add(language, 0, 1);
            viewProfile.Anchor = AnchorStyles.Left;
            viewProfile.Margin = new Padding(4, 2, 8, 0);
            viewProfile.Click += (sender, args) => ShowProfile();
            tips.SetToolTip(viewProfile, "Review the latest local timings, including the slowest gameplay frames. Updates every five seconds during play.");
            support.Controls.Add(viewProfile, 1, 1);
            copyLogs.Anchor = AnchorStyles.Left;
            copyLogs.Margin = new Padding(4, 2, 0, 0);
            copyLogs.Click += async (sender, args) => await CopyLogs();
            tips.SetToolTip(copyLogs, "Copy a compatibility report and review it before sharing. Nothing is uploaded.");
            support.Controls.Add(copyLogs, 2, 1);
            header.Controls.Add(support);
            supportPanel = support;
            var divider = new Panel { Dock = DockStyle.Top, Height = 2, BackColor = Accent };

            var body = new TableLayoutPanel {
                Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 6, Padding = new Padding(18, 14, 18, 12), TabIndex = 1
            };
            // Without this the page keeps its widest width and runs off the right edge of a small window.
            body.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            body.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            body.RowStyles.Add(new RowStyle(SizeType.Absolute, 112));
            body.RowStyles.Add(new RowStyle(SizeType.AutoSize));

            fork.AccessibleName = "PZ: RE game folder";
            version.AccessibleName = "Stock game build";
            details.AccessibleName = "Mod details and messages";
            grid.AccessibleName = "Available mods";
            var path = Toolbar(1, Caption("Game folder"), Wrap(fork), browse, Caption("Stock build"), Wrap(version));
            path.ColumnStyles[4] = new ColumnStyle(SizeType.Absolute, 102);
            browse.Click += async (sender, args) => await Browse();
            body.Controls.Add(path, 0, 0);

            presetBox.DrawMode = DrawMode.OwnerDrawFixed;
            presetBox.ItemHeight = 22;
            presetBox.DrawItem += (sender, args) =>
            {
                if (args.Index < 0) return;
                bool sel = (args.State & DrawItemState.Selected) != 0;
                using (var bg = new SolidBrush(sel ? Chosen : Field))
                    args.Graphics.FillRectangle(bg, args.Bounds);
                TextRenderer.DrawText(args.Graphics, presetBox.Items[args.Index].ToString(), presetBox.Font,
                    new Rectangle(args.Bounds.Left + 6, args.Bounds.Top, args.Bounds.Width - 6, args.Bounds.Height),
                    Paper, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            };
            presetBox.SelectedIndexChanged += (sender, args) => { if (!updating) ApplySelectedPreset(); };
            savePreset.Click += (sender, args) => SaveCurrentPreset();
            deletePreset.Click += (sender, args) => DeleteSelectedPreset();
            exportList.Click += (sender, args) => ExportModList();
            importList.Click += (sender, args) => ImportModList();
            sandboxBtn.Click += async (sender, args) => await OpenSandboxOptions();
            tips.SetToolTip(presetBox, "Switch between saved mod selection presets.");
            tips.SetToolTip(savePreset, "Save the current checked mods and load order as a reusable preset.");
            tips.SetToolTip(deletePreset, "Delete the currently selected preset.");
            tips.SetToolTip(exportList, "Export the current mod selection and load order to a JSON or TXT file.");
            tips.SetToolTip(importList, "Import a saved mod list (JSON or TXT), highlighting missing mods and dependencies.");
            tips.SetToolTip(sandboxBtn, "Pre-configure mod-specific sandbox-options.txt settings before launching PZ: RE.");
            var presetBar = Toolbar(4, Caption("Presets"), presetBox, savePreset, deletePreset, new Panel { Height = 1 }, exportList, importList, sandboxBtn);
            presetBar.Margin = new Padding(0, 10, 0, 0);
            body.Controls.Add(presetBar, 0, 1);

            var filters = Toolbar(2, count, Caption("Search (Ctrl+F)"), Wrap(search), selectedOnly, refresh, sort, forceTry);
            filters.Margin = new Padding(0, 10, 0, 10);
            tips.SetToolTip(search, "Find a name, mod ID or source (Ctrl+F). Press Esc to clear.");
            search.TextChanged += (sender, args) => FilterMods();
            selectedOnly.CheckedChanged += (sender, args) => FilterMods();
            refresh.Click += async (sender, args) => await RefreshList();
            sort.Click += (sender, args) => SortSelection();
            forceTry.Click += (sender, args) => ToggleForced();
            tips.SetToolTip(forceTry, "Let a blocked mod try to run on this PZ: RE build anyway. It can still fail in the game; check the startup report.");
            tips.SetToolTip(sort, "Order all checked mods by dependency and load rules. Load mods or Launch saves the order.");
            body.Controls.Add(filters, 0, 2);

            StyleGrid(grid);
            grid.Columns.Add(new DataGridViewCheckBoxColumn { HeaderText = "Use", Width = 58, SortMode = DataGridViewColumnSortMode.NotSortable });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Order", Width = 74, ReadOnly = true, ValueType = typeof(int) });
            grid.Columns[1].DefaultCellStyle.ForeColor = Accent;
            grid.Columns[1].DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleCenter;
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Mod", AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Compatibility", Width = 224, ReadOnly = true });
            grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Source", Width = 142, ReadOnly = true });
            grid.Columns[0].HeaderCell.Style.Alignment = DataGridViewContentAlignment.MiddleCenter;
            grid.Columns[1].HeaderCell.Style.Alignment = DataGridViewContentAlignment.MiddleCenter;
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
            var infoFrame = new Panel { Dock = DockStyle.Fill, Margin = new Padding(0, 10, 0, 0), BackColor = Line, Padding = new Padding(1) };
            var infoAccent = new Panel { Dock = DockStyle.Left, Width = 3, BackColor = Accent };
            var info = new Panel { Dock = DockStyle.Fill, BackColor = Panel, Padding = new Padding(14, 2, 12, 6) };
            dependencies.Dock = DockStyle.Top;
            dependencies.Height = 30;
            dependencies.Font = new Font("Segoe UI", 9.5f, FontStyle.Bold);
            dependencies.ForeColor = Paper;
            details.ForeColor = Muted;
            details.BackColor = Panel;
            info.Controls.Add(details);
            info.Controls.Add(dependencies);
            infoFrame.Controls.Add(info);
            infoFrame.Controls.Add(infoAccent);
            body.Controls.Add(infoFrame, 0, 4);

            // The options wrap onto a second line when the window or the language needs the room.
            // Its height follows its real width: left to AutoSize, the row reserves room for one option per line.
            var options = new FlowLayoutPanel { Anchor = AnchorStyles.Left | AnchorStyles.Right, WrapContents = true, Height = 36 };
            foreach (var option in new[] { includeLocal, replaceNativeUi, classicVanillaUi, safeVulkan, olderGpu, devDebug })
            {
                option.Margin = new Padding(0, 6, 12, 2);
                options.Controls.Add(option);
            }
            var actions = Toolbar(0, options, restore, load, launch);
            options.Anchor = AnchorStyles.Left | AnchorStyles.Right;
            fitOptions = () =>
            {
                int room = body.ClientSize.Width - body.Padding.Horizontal - actions.Margin.Horizontal -
                    new Control[] { restore, load, launch }.Sum(button => button.Width + button.Margin.Horizontal);
                int used = 0, lines = 1, line = 0;
                foreach (Control option in options.Controls)
                {
                    int width = option.Width + option.Margin.Horizontal;
                    line = Math.Max(line, option.Height + option.Margin.Vertical);
                    if (used > 0 && used + width > room) { lines++; used = 0; }
                    used += width;
                }
                options.Height = Math.Max(36, lines * line);
            };
            body.SizeChanged += (sender, args) => fitOptions();
            actions.Margin = new Padding(0, 12, 0, 0);
            classicVanillaUi.CheckedChanged += (sender, args) =>
            {
                if (classicVanillaUi.Checked && !replaceNativeUi.Checked)
                    replaceNativeUi.Checked = true;
            };
            replaceNativeUi.CheckedChanged += (sender, args) =>
            {
                if (!replaceNativeUi.Checked && classicVanillaUi.Checked)
                    classicVanillaUi.Checked = false;
            };
            launch.Click += async (sender, args) => await PrepareSelection(true);
            load.Click += async (sender, args) => await PrepareSelection(false);
            restore.Click += async (sender, args) => await Restore();
            tips.SetToolTip(restore, "Clear the saved runtime profile. The next launch will start without these mods.");
            tips.SetToolTip(replaceNativeUi, "Use the selected mods' interface during play and on the title and pause screens on supported builds. The fork UI returns when mods have nothing to draw.");
            tips.SetToolTip(classicVanillaUi, "Inject stock Project Zomboid's classic Lua HUD, inventory, hotbar, sidebar, and skills UI in place of PZ:RE's fork UI — even with no UI mods enabled.");
            tips.SetToolTip(safeVulkan, "Disable third-party Vulkan overlay layers and scalarize PhysicalStorageBuffer struct loads (fixes AMD Vega / Ryzen 4000-5000 iGPU ERROR_UNKNOWN startup crashes).");
            tips.SetToolTip(olderGpu, "For older Intel graphics (such as UHD Graphics G1) that crash at startup with missing shaderInt64 or VK_EXT_extended_dynamic_state3. Experimental. Cards that have these features are not affected.");
            tips.SetToolTip(devDebug, "Opt-in verbose Dev Debug logging: writes timestamped Lua tracebacks, API fallback callers, UI events, and world position heartbeats to dev-debug.log.");
            body.Controls.Add(actions, 0, 5);

            var statusBar = new Panel { Dock = DockStyle.Bottom, Height = 36, BackColor = Panel };
            var statusTop = new Panel { Dock = DockStyle.Top, Height = 1, BackColor = Line };
            status.ForeColor = Paper;
            status.BackColor = statusBar.BackColor;
            bakeProgressHost.BackColor = statusBar.BackColor;
            bakeProgressHost.Controls.Add(bakeProgressBar);
            statusBar.Controls.Add(status);
            statusBar.Controls.Add(bakeProgressHost);
            statusBar.Controls.Add(statusTop);
            bakeProgressHandler = (msg, frac) =>
            {
                if (IsDisposed) return;
                try
                {
                    BeginInvoke(new Action(() =>
                    {
                        if (IsDisposed) return;
                        if (msg == null)
                        {
                            bakeProgressHost.Visible = false;
                            bakeProgressBar.SetProgress(null);
                            return;
                        }
                        if (msg.Length > 0) status.Text = BridgeText.Progress(msg);
                        bakeProgressBar.SetProgress(frac);
                        if (!bakeProgressHost.Visible) bakeProgressHost.Visible = true;
                    }));
                }
                catch { }
            };
            BakeProgress.Updated += bakeProgressHandler;
            FormClosed += (s, e) => { if (bakeProgressHandler != null) BakeProgress.Updated -= bakeProgressHandler; };

            modsBodyPanel = body;
            tabModsBtn.FlatAppearance.BorderSize = 0;
            tabModsBtn.FlatAppearance.MouseOverBackColor = Raised;
            tabMapsBtn.FlatAppearance.BorderSize = 0;
            tabMapsBtn.FlatAppearance.MouseOverBackColor = Raised;
            tabModsBtn.Paint += (s, args) =>
            {
                if (!showingMapsTab)
                    using (var b = new SolidBrush(Accent))
                        args.Graphics.FillRectangle(b, 0, tabModsBtn.Height - 3, tabModsBtn.Width, 3);
            };
            tabMapsBtn.Paint += (s, args) =>
            {
                if (showingMapsTab)
                    using (var b = new SolidBrush(Accent))
                        args.Graphics.FillRectangle(b, 0, tabMapsBtn.Height - 3, tabMapsBtn.Width, 3);
            };
            tabModsBtn.Click += (s, args) => SwitchMainTab(false);
            tabMapsBtn.Click += (s, args) => SwitchMainTab(true);
            mapOverlapPanel.RescanRequested += () => RefreshMapOverlapsView();

            var tabStrip = new Panel { Dock = DockStyle.Top, Height = 36, BackColor = Panel, Padding = new Padding(14, 0, 14, 0) };
            var tabBottom = new Panel { Dock = DockStyle.Bottom, Height = 1, BackColor = Line };
            tabStrip.Controls.Add(tabMapsBtn);
            tabStrip.Controls.Add(tabModsBtn);
            tabStrip.Controls.Add(tabBottom);

            Controls.Add(body);
            Controls.Add(mapOverlapPanel);
            Controls.Add(tabStrip);
            Controls.Add(statusBar);
            Controls.Add(divider);
            Controls.Add(header);

            tips.SetToolTip(includeLocal, "Include Zomboid\\mods and local Workshop projects.");
            tips.SetToolTip(launch, "Save the checked mods and start PZ: RE with that selection.");
            tips.SetToolTip(load, "Save the checked mods. A new item bake can take up to 7 minutes, and crafting up to 4. A saved bake is reused.");
            details.Text = DetailsHint;
            status.Text = "Looking for PZ: RE...";
            LoadArtwork();
            RefreshPresetsList(null);
            toolbars.AddRange(new[] { path, presetBar, filters });
            language.SelectedIndexChanged += (sender, args) => ApplyLanguage();
            Shown += async (sender, args) => await RefreshList();
        }

        private void ApplyLanguage()
        {
            if (language.SelectedIndex < 0) return;
            BridgeText.Use(StockTranslations.Codes[language.SelectedIndex]);
            if (designedSupport == null)
            {
                designedMinimum = MinimumSize;
                designedSupport = supportPanel.ColumnStyles.Cast<ColumnStyle>().Select(column => column.Width)
                    .Concat(new[] { (float)supportPanel.Width }).ToArray();
            }
            SuspendLayout();
            try
            {
                BridgeText.Apply(this, tips);
                supportPanel.ColumnStyles[1].Width = Math.Max(designedSupport[1], viewProfile.Width + viewProfile.Margin.Horizontal);
                supportPanel.ColumnStyles[2].Width = Math.Max(designedSupport[2], copyLogs.Width + copyLogs.Margin.Horizontal);
                supportPanel.Width = (int)(designedSupport[3] + supportPanel.ColumnStyles[1].Width - designedSupport[1] +
                    supportPanel.ColumnStyles[2].Width - designedSupport[2]);
                if (presetBox.Items.Count > 0)
                {
                    bool previous = updating;
                    updating = true;
                    try { presetBox.Items[0] = T("(Select preset...)"); }
                    finally { updating = previous; }
                }
            }
            finally { ResumeLayout(true); }
            UpdateSandboxButtonLabel(selectionRoot);
            mapOverlapPanel.ApplyLanguage();
            ShowMapsTabCount();
            foreach (var row in modRows.Values)
            {
                var mod = (WorkshopMod)row.Tag;
                row.Cells[3].Value = CompatibilityLabel(mod);
                row.Cells[4].Value = SourceLabel(mod);
            }
            if (catalog != null) FilterMods();
            // Longer translations must not push buttons off the window, or squeeze the list when the options wrap.
            int needed = toolbars.Max(bar => ToolbarWidth(bar)) + modsBodyPanel.Padding.Horizontal + Width - ClientSize.Width;
            MinimumSize = new Size(Math.Min(Math.Max(designedMinimum.Width, needed), Screen.FromControl(this).WorkingArea.Width),
                designedMinimum.Height);
            fitOptions();
            ShowDetails();
            if (scanStatus != null && status.Text == shownScanStatus)
                status.Text = shownScanStatus = scanStatus();
        }

        // The finished scan's status line, kept so that it can be shown again in another language.
        private Func<string> scanStatus;
        private Action fitOptions;
        private string shownScanStatus;

        private static string T(string english) { return BridgeText.T(english); }
        private static string F(string english, params object[] values) { return BridgeText.F(english, values); }

        private static string CompatibilityLabel(WorkshopMod mod)
        {
            return T(mod.RuntimeBlocker == null ? mod.Status : "Dependency blocked");
        }

        private static string SourceLabel(WorkshopMod mod)
        {
            return mod.WorkshopId ?? T(mod.WorkshopDraft ? "Workshop draft" : "Local");
        }

        private void SwitchMainTab(bool mapsTab)
        {
            showingMapsTab = mapsTab;
            if (modsBodyPanel != null) modsBodyPanel.Visible = !mapsTab;
            mapOverlapPanel.Visible = mapsTab;
            tabModsBtn.ForeColor = mapsTab ? Muted : Paper;
            tabMapsBtn.ForeColor = mapsTab ? Paper : Muted;
            tabModsBtn.Invalidate();
            tabMapsBtn.Invalidate();
            if (mapsTab)
                RefreshMapOverlapsView();
        }

        private void RefreshMapOverlapsView()
        {
            var selected = new List<WorkshopMod>();
            foreach (string id in selectionOrder)
            {
                DataGridViewRow row;
                var mod = modRows.TryGetValue(id, out row) ? row.Tag as WorkshopMod : null;
                if (mod != null) selected.Add(mod);
            }
            sharedMapCells = mapOverlapPanel.RefreshMaps(catalog, selected.ToArray());
            ShowMapsTabCount();
        }

        private int sharedMapCells;

        private void ShowMapsTabCount()
        {
            tabMapsBtn.Text = T("Map Overlaps") + (sharedMapCells > 0 ? " (" + sharedMapCells + ")" : "");
            BridgeText.Fit(tabMapsBtn);
        }

        private ModPreset BuildCurrentPreset(string name)
        {
            var preset = new ModPreset {
                Name = name,
                StockVersion = version.Text.Trim(),
                ReplaceForkUi = replaceNativeUi.Checked,
                ClassicVanillaUi = classicVanillaUi.Checked
            };
            foreach (string id in selectionOrder)
            {
                DataGridViewRow row;
                var mod = modRows.TryGetValue(id, out row) ? row.Tag as WorkshopMod : null;
                preset.Mods.Add(new ModListEntry {
                    ModId = id,
                    WorkshopId = mod != null ? (mod.WorkshopId ?? "") : "",
                    Name = mod != null ? mod.Name : id
                });
            }
            return preset;
        }

        private void RefreshPresetsList(string selectName)
        {
            bool prev = updating;
            updating = true;
            try
            {
                presetBox.Items.Clear();
                presetBox.Items.Add(T("(Select preset...)"));
                foreach (string name in ModPresetStore.ListPresets())
                    presetBox.Items.Add(name);
                if (!string.IsNullOrEmpty(selectName))
                {
                    int idx = presetBox.Items.IndexOf(selectName);
                    presetBox.SelectedIndex = idx >= 0 ? idx : 0;
                }
                else
                {
                    presetBox.SelectedIndex = 0;
                }
                deletePreset.Enabled = !busy && presetBox.SelectedIndex > 0;
            }
            finally { updating = prev; }
        }

        private void SaveCurrentPreset()
        {
            if (selectionOrder.Length == 0)
            {
                SetStatus(T("Check at least one mod before saving a preset."));
                return;
            }
            string defaultName = presetBox.SelectedIndex > 0 ? presetBox.SelectedItem.ToString() : T("My Modpack");
            string name = PromptInput(T("Save Mod Preset"), T("Preset name:"), defaultName);
            if (string.IsNullOrWhiteSpace(name)) return;
            try
            {
                ModPresetStore.SavePreset(BuildCurrentPreset(name.Trim()));
                RefreshPresetsList(name.Trim());
                SetStatus(F("Saved preset \"{0}\" ({1} mods).", name.Trim(), selectionOrder.Length));
            }
            catch (Exception ex) { SetStatus(F("Could not save preset: {0}", ex.Message)); }
        }

        private void DeleteSelectedPreset()
        {
            if (presetBox.SelectedIndex <= 0) return;
            string name = presetBox.SelectedItem.ToString();
            ModPresetStore.DeletePreset(name);
            RefreshPresetsList(null);
            SetStatus(F("Deleted preset \"{0}\".", name));
        }

        private void ApplySelectedPreset()
        {
            deletePreset.Enabled = !busy && presetBox.SelectedIndex > 0;
            if (presetBox.SelectedIndex <= 0 || catalog == null) return;
            string name = presetBox.SelectedItem.ToString();
            try
            {
                var preset = ModPresetStore.LoadPreset(name);
                ApplyImportedPreset(preset, false, F("Preset: {0}", name), false);
            }
            catch (Exception ex) { SetStatus(F("Could not load preset: {0}", ex.Message)); }
        }

        private void ExportModList()
        {
            if (selectionOrder.Length == 0)
            {
                SetStatus(T("Check at least one mod before exporting."));
                return;
            }
            using (var dlg = new SaveFileDialog {
                Title = T("Export PZ:RE Mod List"),
                Filter = "JSON Mod List (*.json)|*.json|Plain Text Mod List (*.txt)|*.txt",
                FileName = (presetBox.SelectedIndex > 0 ? presetBox.SelectedItem.ToString() : "pzre-modlist") + ".json"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    var preset = BuildCurrentPreset(Path.GetFileNameWithoutExtension(dlg.FileName));
                    ModPresetStore.ExportToFile(dlg.FileName, preset);
                    SetStatus(F("Exported {0} mods to {1}.", preset.Mods.Count, Path.GetFileName(dlg.FileName)));
                }
                catch (Exception ex) { SetStatus(F("Export failed: {0}", ex.Message)); }
            }
        }

        private void ImportModList()
        {
            if (catalog == null)
            {
                SetStatus(T("Wait for mod scan to finish first."));
                return;
            }
            using (var dlg = new OpenFileDialog {
                Title = T("Import PZ:RE Mod List"),
                Filter = "Mod Lists (*.json;*.txt)|*.json;*.txt|JSON (*.json)|*.json|Text (*.txt)|*.txt|All files (*.*)|*.*"
            })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    var preset = ModPresetStore.ImportFromFile(dlg.FileName);
                    ApplyImportedPreset(preset, true, Path.GetFileName(dlg.FileName), true);
                }
                catch (Exception ex) { SetStatus(F("Import failed: {0}", ex.Message)); }
            }
        }

        private void ApplyImportedPreset(ModPreset preset, bool showReviewDialog, string sourceLabel, bool allowMergePrompt)
        {
            var matched = new List<string>();
            var missing = new List<ModListEntry>();
            var unresolvedDeps = new List<string>();
            var byId = catalog.Mods.ToDictionary(m => m.Id, StringComparer.OrdinalIgnoreCase);

            foreach (var entry in preset.Mods)
            {
                WorkshopMod mod;
                if (byId.TryGetValue(entry.ModId, out mod))
                {
                    if (!matched.Contains(mod.Id, StringComparer.Ordinal))
                        matched.Add(mod.Id);
                }
                else
                {
                    missing.Add(entry);
                }
            }
            foreach (string id in matched)
            {
                WorkshopMod mod = byId[id];
                foreach (string req in mod.Requires)
                {
                    if (!Catalog.IsEmbedded(mod, req) && !byId.ContainsKey(req))
                    {
                        string msg = F("{0} requires {1} (missing)", mod.Name, req);
                        if (!unresolvedDeps.Contains(msg)) unresolvedDeps.Add(msg);
                    }
                }
            }

            bool merge = false;
            if (showReviewDialog || missing.Count > 0 || unresolvedDeps.Count > 0)
            {
                using (var review = new ModImportDialog(sourceLabel, preset.Mods.Count, matched, missing, unresolvedDeps, windowIcon))
                {
                    if (review.ShowDialog(this) != DialogResult.OK)
                        return;
                    merge = allowMergePrompt && review.MergeSelection;
                }
            }

            var combined = merge
                ? selectionOrder.Concat(matched.Where(id => !selectionOrder.Contains(id, StringComparer.Ordinal))).ToArray()
                : matched.ToArray();
            if (!merge)
                replaceNativeUi.Checked = preset.ReplaceForkUi;
            classicVanillaUi.Checked = preset.ClassicVanillaUi;
            Fill(catalog, combined, selectionRoot, true);
            SetStatus(F(merge ? "Merged {0} mods from {1}." : "Loaded {0} mods from {1}.", matched.Count, sourceLabel) +
                (missing.Count > 0 ? " " + F("{0} missing.", missing.Count) : ""));
        }

        private async Task OpenSandboxOptions()
        {
            if (busy) return;
            if (catalog == null)
            {
                SetStatus(T("Wait for mod scan to finish first."));
                return;
            }
            string root = NormalizeRoot(fork.Text.Trim());
            if (root.Length == 0)
            {
                SetStatus(T("Select your PZ: RE game folder first."));
                return;
            }
            var selectedMods = selectionOrder
                .Select(id => { DataGridViewRow r; return modRows.TryGetValue(id, out r) ? r.Tag as WorkshopMod : null; })
                .Where(m => m != null).ToList();
            if (selectedMods.Count == 0)
            {
                SetStatus(T("Check at least one mod to configure its sandbox options."));
                return;
            }
            string lang = language.SelectedIndex >= 0 && language.SelectedIndex < StockTranslations.Codes.Length
                ? StockTranslations.Codes[language.SelectedIndex] : "EN";
            SetStatus(T("Reading mod sandbox options..."));
            SetBusy(true);
            List<ModSandboxOption> options;
            Dictionary<string, string> overrides;
            try
            {
                options = await Task.Run(() => SandboxOptionsStore.ScanOptions(selectedMods, lang));
                overrides = await Task.Run(() => SandboxOptionsStore.LoadOverrides(root));
            }
            finally { SetBusy(false); }
            SetStatus(F("Loaded {0} mod sandbox option(s).", options.Count));
            using (var dlg = new SandboxOptionsDialog(options, overrides, windowIcon))
            {
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    SandboxOptionsStore.SaveOverrides(root, dlg.ResultOverrides);
                    UpdateSandboxButtonLabel(root);
                    SetStatus(F("Saved {0} mod sandbox override(s). Click Load mods or Launch PZ:RE to apply.", dlg.ResultOverrides.Count));
                }
            }
        }

        private async Task InstallFadedModInstaller(Button trigger)
        {
            const string releaseUrl = "https://github.com/FadedMods/faded-local-mod-installer/releases/latest";
            const string zipUrl = "https://github.com/FadedMods/faded-local-mod-installer/releases/download/faded-local-mod-installer-0.2.3/FadedLocalModInstaller-0.2.3-windows.zip";
            string installDir = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "FadedLocalModInstaller");
            string existingExe = Directory.Exists(installDir)
                ? Directory.GetFiles(installDir, "*.exe", SearchOption.AllDirectories).FirstOrDefault()
                : null;
            if (existingExe != null)
            {
                OpenReportTarget(this, existingExe);
                return;
            }
            if (MessageBox.Show(this,
                T("Download and install the Faded Local Mod Installer to this folder?") + "\n" + installDir,
                T("Faded Mod Installer"), MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
                return;
            trigger.Enabled = false;
            string oldText = trigger.Text;
            trigger.Text = T("Installing...");
            SetStatus(T("Downloading Faded Local Mod Installer..."));
            try
            {
                string launched = await Task.Run(() =>
                {
                    System.Net.ServicePointManager.SecurityProtocol |= (System.Net.SecurityProtocolType)3072;
                    Directory.CreateDirectory(installDir);
                    string zipPath = Path.Combine(installDir, "FadedLocalModInstaller.zip");
                    using (var wc = new System.Net.WebClient())
                    {
                        wc.Headers.Add("User-Agent", "PZRE-Workshop-Bridge");
                        wc.DownloadFile(zipUrl, zipPath);
                    }
                    var psi = new ProcessStartInfo("powershell.exe",
                        "-NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '" +
                        zipPath.Replace("'", "''") + "' -DestinationPath '" +
                        installDir.Replace("'", "''") + "' -Force\"") {
                        UseShellExecute = false, CreateNoWindow = true
                    };
                    using (var p = Process.Start(psi))
                        if (p != null) p.WaitForExit(60000);
                    try { File.Delete(zipPath); } catch { }
                    return Directory.GetFiles(installDir, "*.exe", SearchOption.AllDirectories).FirstOrDefault();
                });
                if (!string.IsNullOrEmpty(launched))
                {
                    SetStatus(T("Installed and launched Faded Local Mod Installer."));
                    OpenReportTarget(this, launched);
                }
                else
                {
                    SetStatus(T("Downloaded installer, opening releases page."));
                    OpenReportTarget(this, releaseUrl);
                }
            }
            catch (Exception error)
            {
                SetStatus(F("Could not download installer: {0}", error.Message));
                OpenReportTarget(this, releaseUrl);
            }
            finally
            {
                if (!IsDisposed)
                {
                    trigger.Text = oldText;
                    trigger.Enabled = true;
                }
            }
        }

        private void UpdateSandboxButtonLabel(string root)
        {
            int countOverrides = string.IsNullOrEmpty(root) ? 0 : SandboxOptionsStore.LoadOverrides(root).Count;
            sandboxBtn.Text = countOverrides > 0 ? F("Sandbox ({0})", countOverrides) : T("Sandbox options");
            BridgeText.Fit(sandboxBtn);
        }

        private string PromptInput(string title, string prompt, string defaultValue)
        {
            using (var f = new Form {
                Text = title, Icon = windowIcon, FormBorderStyle = FormBorderStyle.FixedDialog,
                StartPosition = FormStartPosition.CenterParent, MaximizeBox = false, MinimizeBox = false,
                ClientSize = new Size(380, 128), BackColor = Ink, ForeColor = Paper, Font = new Font("Segoe UI", 9.5f)
            })
            {
                f.HandleCreated += (s, e) => { try { int dark = 1; DwmSetWindowAttribute(f.Handle, 20, ref dark, sizeof(int)); } catch { } };
                var lbl = new Label { Text = prompt, Left = 16, Top = 14, AutoSize = true, ForeColor = Muted };
                var tb = new TextBox { Text = defaultValue, Left = 16, Top = 38, Width = 348, BackColor = Field, ForeColor = Paper, BorderStyle = BorderStyle.FixedSingle };
                var ok = new BridgeButton(T("Save"), true) { Left = 260, Top = 78, Width = 104, DialogResult = DialogResult.OK };
                var cancel = new BridgeButton(T("Cancel"), false) { Left = 152, Top = 78, Width = 98, DialogResult = DialogResult.Cancel };
                f.Controls.AddRange(new Control[] { lbl, tb, cancel, ok });
                f.AcceptButton = ok;
                f.CancelButton = cancel;
                return f.ShowDialog(this) == DialogResult.OK ? tb.Text : null;
            }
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

        // The narrowest a toolbar can be: its stretching column may shrink, its buttons may not.
        private static int ToolbarWidth(TableLayoutPanel bar)
        {
            int width = 0;
            foreach (Control item in bar.Controls)
                width += item.Margin.Horizontal + (bar.ColumnStyles[bar.GetColumn(item)].SizeType == SizeType.Percent
                    ? (item is Panel && item.Controls.Count == 0 ? 0 : 140) : item.Width);
            return width;
        }

        private static TableLayoutPanel Toolbar(int fill, params Control[] items)
        {
            var row = new TableLayoutPanel {
                ColumnCount = items.Length, RowCount = 1, AutoSize = true, Dock = DockStyle.Fill, Margin = Padding.Empty
            };
            for (int i = 0; i < items.Length; i++)
            {
                row.ColumnStyles.Add(i == fill ? new ColumnStyle(SizeType.Percent, 100) : new ColumnStyle(SizeType.AutoSize));
                var item = items[i];
                if (item.Dock == DockStyle.None) item.Anchor = AnchorStyles.Left;
                item.Margin = new Padding(i == 0 ? 0 : 12, 0, 0, 0);
                item.TabIndex = i;
                row.Controls.Add(item, i, 0);
            }
            return row;
        }

        private static void StyleGrid(DataGridView grid)
        {
            grid.BackgroundColor = Field;
            grid.Margin = Padding.Empty;
            grid.GridColor = Line;
            grid.EnableHeadersVisualStyles = false;
            grid.ColumnHeadersBorderStyle = DataGridViewHeaderBorderStyle.None;
            grid.CellBorderStyle = DataGridViewCellBorderStyle.SingleHorizontal;
            grid.ColumnHeadersHeight = 38;
            grid.ColumnHeadersHeightSizeMode = DataGridViewColumnHeadersHeightSizeMode.DisableResizing;
            grid.RowTemplate.Height = 34;
            grid.DefaultCellStyle.BackColor = Panel;
            grid.DefaultCellStyle.ForeColor = Paper;
            grid.DefaultCellStyle.SelectionBackColor = Chosen;
            grid.DefaultCellStyle.SelectionForeColor = Paper;
            grid.DefaultCellStyle.Padding = new Padding(8, 0, 0, 0);
            grid.AlternatingRowsDefaultCellStyle.BackColor = Field;
            grid.AlternatingRowsDefaultCellStyle.SelectionBackColor = Chosen;
            grid.AlternatingRowsDefaultCellStyle.SelectionForeColor = Paper;
            grid.ColumnHeadersDefaultCellStyle.BackColor = Raised;
            grid.ColumnHeadersDefaultCellStyle.ForeColor = Paper;
            grid.ColumnHeadersDefaultCellStyle.SelectionBackColor = Raised;
            grid.ColumnHeadersDefaultCellStyle.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            grid.ColumnHeadersDefaultCellStyle.Padding = new Padding(8, 0, 0, 0);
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
                Padding = new Padding(1), BackColor = ControlEdge
            };
            var inner = new Panel { Dock = DockStyle.Fill, BackColor = Field };
            box.BorderStyle = BorderStyle.None;
            box.BackColor = Field;
            box.ForeColor = Paper;
            box.Enter += (sender, args) => wrap.BackColor = Accent;
            box.Leave += (sender, args) => wrap.BackColor = ControlEdge;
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
                Description = T("Select the PZ: RE folder containing pz.exe"), SelectedPath = fork.Text, ShowNewFolderButton = false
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

        private const string DetailsHint = "Check the mods you want to use, then click Launch. Load mods saves the selection for later.";
        private string shownHint = DetailsHint;

        private void ShowDetails()
        {
            if (updating)
                return;
            var mod = grid.CurrentRow == null ? null : grid.CurrentRow.Tag as WorkshopMod;
            dependencies.Text = T("Dependencies") + "  " + (mod == null ? T("Select a mod") : mod.Requires.Length == 0 ? T("None") :
                string.Join(", ", mod.Requires.Select(id => DescribeDependency(mod, id))));
            tips.SetToolTip(dependencies, dependencies.Text);
            if (mod == null)
            {
                if (details.Text == shownHint) details.Text = shownHint = T(DetailsHint);
                return;
            }
            details.Text = mod.Id + "  \u00b7  " + mod.ContentVersion + "  \u00b7  " + BridgeText.Detail(mod.Detail) +
                (mod.RuntimeBlocker == null ? "" : Environment.NewLine + mod.RuntimeBlocker) +
                (mod.LoadModAfter.Length == 0 ? "" : Environment.NewLine + T("Load after") + "  " + string.Join(", ", mod.LoadModAfter)) +
                (mod.LoadModBefore.Length == 0 ? "" : Environment.NewLine + T("Load before") + "  " + string.Join(", ", mod.LoadModBefore)) +
                Environment.NewLine + mod.Folder;
        }

        private string DescribeDependency(WorkshopMod mod, string id)
        {
            DataGridViewRow row;
            if (Catalog.IsEmbedded(mod, id))
                return id + (id.Equals("ZombieBuddy", StringComparison.OrdinalIgnoreCase)
                    ? T(" (compatibility API via FJL)") : T(" (built in)"));
            if (!modRows.TryGetValue(id, out row))
                return id + T(" (missing)");
            var required = (WorkshopMod)row.Tag;
            string name = required.Name == id ? id : required.Name + " [" + id + "]";
            return name + T(row.Cells[0].ReadOnly ? " (blocked)" : Equals(row.Cells[0].Value, true) ? " (checked)" : " (available)");
        }

        private void ToggleForced()
        {
            var row = grid.CurrentRow;
            var mod = row == null ? null : row.Tag as WorkshopMod;
            if (mod == null || catalog == null)
                return;
            bool now = !forced.Contains(mod.Id);
            if (now) forced.Add(mod.Id); else forced.Remove(mod.Id);
            string[] keep = selectionOrder;
            Fill(catalog, keep, selectionRoot);
            SetStatus(F(now ? "{0} will be tried anyway on this build. It can still fail; check the startup report."
                : "{0} is back to normal compatibility checks.", mod.Name));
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
            var resolved = catalog.Resolve(requested, TryMod, true);
            var parent = enable ? null : resolved.FirstOrDefault(m => m.Requires.Contains(mod.Id) && !Catalog.IsEmbedded(m, mod.Id));
            if (parent != null)
            {
                SetStatus(F("{0} requires {1}. Uncheck {0} first.", parent.Name, mod.Name));
                UpdateChecks(selectionOrder);
                return;
            }
            string[] order = resolved.Select(m => m.Id).ToArray();
            string[] added = order.Except(requested).ToArray();
            UpdateChecks(order);
            SetStatus(F("{0} checked.", order.Length) + (added.Length == 0 ? "" : " " + F("Also selected {0}.", string.Join(", ", added))));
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
            FilterMods();
        }

        protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
        {
            if (!busy && keyData == (Keys.Control | Keys.F)) {
                search.Focus();
                search.SelectAll();
                return true;
            }
            if (keyData == Keys.Escape && search.Focused && search.TextLength > 0) {
                search.Clear();
                return true;
            }
            return base.ProcessCmdKey(ref msg, keyData);
        }

        private void FilterMods()
        {
            if (updating) return;
            string query = search.Text.Trim();
            int visible = 0;
            updating = true;
            try
            {
                foreach (DataGridViewRow row in grid.Rows)
                {
                    var mod = (WorkshopMod)row.Tag;
                    bool show = (!selectedOnly.Checked || Equals(row.Cells[0].Value, true)) &&
                        (query.Length == 0 || mod.Name.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0 ||
                         mod.Id.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0 ||
                         row.Cells[4].Value.ToString().IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0);
                    if (row.Visible != show) row.Visible = show;
                    if (show) visible++;
                }
                if (visible > 0 && grid.CurrentRow == null)
                    grid.CurrentCell = grid.Rows[grid.Rows.GetFirstRow(DataGridViewElementStates.Visible)].Cells[2];
            }
            finally { updating = false; }
            count.Text = F("{0} selected  /  {1} shown", selectionOrder.Length, visible);
            ShowDetails();
            if (visible == 0)
                details.Text = T(modRows.Count == 0 ? "No mods found. Check the game folder and scan settings." :
                    "No matching mods. Clear the search or turn off Selected only.");
        }

        private void SortSelection()
        {
            grid.EndEdit();
            if (busy || catalog == null || selectionOrder.Length == 0)
                return;
            var conflicts = new List<string>();
            var order = ModOrder.Sort(catalog, selectionOrder, conflicts);
            Fill(catalog, order, selectionRoot, true);
            SetStatus(F("Sorted {0} mods.", order.Length) + " " + (conflicts.Count == 0 ?
                T("Load mods or Launch saves this order.") : conflicts[0]));
            if (conflicts.Count != 0)
                tips.SetToolTip(status, string.Join(Environment.NewLine, conflicts));
        }

        private async Task PrepareSelection(bool start)
        {
            grid.EndEdit();
            await Work(T("Reading Workshop and local mods..."), async () =>
            {
                string root = await FindFork();
                if (root.Length == 0)
                    throw new InvalidOperationException("PZ: RE was not found. Browse to the folder that contains pz.exe.");
                var installation = new ForkInstall(root);
                var runtime = new ForkRuntime(installation);
                string[] ids = CurrentSelection(root) ?? await Task.Run(() => runtime.SelectedMods());
                Catalog catalog = await Scan();
                SetStatus(F("Preparing {0} selected mod(s). New asset bakes can take several minutes.", ids.Length));
                byte[] profile = null;
                bool useModUi = replaceNativeUi.Checked;
                bool useClassicUi = classicVanillaUi.Checked;
                string locale = StockTranslations.Codes[language.SelectedIndex];
                string bake = await Task.Run(() =>
                {
                    runtime.Install();
                    installation.Install();
                    return runtime.Configure(catalog, ids, new string[0], new string[0], null, out profile, useModUi || useClassicUi, locale, TryMod, useClassicUi);
                });
                Fill(catalog, ids, root);
                tips.SetToolTip(status, string.Join(Environment.NewLine,
                    new[] { bake }.Concat(catalog.Warnings.Take(8)).Where(message => !string.IsNullOrWhiteSpace(message))));
                if (!start)
                    return F("Saved {0} selected mod(s).", ids.Length) + (bake == null ? "" : " " + bake);
                StopWatchingReport();
                bool profiling = profileMods.Checked;
                bool safeVk = safeVulkan.Checked;
                bool debug = devDebug.Checked;
                bool older = olderGpu.Checked;
                Process game = await Task.Run(() => runtime.Launch(profile, true, profiling, safeVk, debug, older));
                if (profiling)
                {
                    profiledPid = game.Id;
                    profiledRoot = root;
                    profileStarted = game.StartTime.ToUniversalTime();
                }
                WatchReport(root, game);
                return T("Started PZ: RE. Waiting for the runtime startup report.");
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
                ids == null ? null : catalog, ids ?? new string[0], StockTranslations.Codes[language.SelectedIndex], safeVulkan.Checked, olderGpu.Checked);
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
                MessageBox.Show(this, error.Message, T("Could not copy logs"), MessageBoxButtons.OK, MessageBoxIcon.Warning);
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
                MessageBox.Show(this, T("Check Profile mods and click Launch. The first report appears after mod startup. " +
                    "Play for at least five seconds for frame timings."), T("Lua mod profiler"));
                return;
            }
            using (var dialog = ReportWindow(text, root, false, true))
                dialog.ShowDialog(this);
        }

        private Form ReportWindow(string report, string root, bool copied, bool profiling = false)
        {
            var dialog = new Form {
                Text = profiling ? "Lua mod profiler" : "Mod compatibility report", BackColor = Ink, ForeColor = Paper, Font = Font, Icon = Icon,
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
            var content = new Panel { Dock = DockStyle.Fill };
            var raw = Wrap(preview);
            content.Controls.Add(raw);
            Control summary = null;
            if (profiling)
            {
                var area = Screen.FromControl(this).WorkingArea;
                dialog.MinimumSize = new Size(760, 460);
                dialog.Size = new Size(Math.Min(1190, area.Width), Math.Min(720, area.Height));
                heading.Text = "Lua performance";
                notice.ForeColor = Muted;
                notice.Height = 46;
                notice.Text = "Phase averages can overlap. Profiling adds overhead. Reopen to refresh. " +
                    "Review IDs and filenames before sharing. Nothing is uploaded.";
                preview.WordWrap = false;
                preview.ScrollBars = ScrollBars.Both;
                summary = ProfileSummary(report);
                BridgeButton toggle = null;
                Action<bool> showRaw = show =>
                {
                    raw.Visible = show;
                    if (summary != null) {
                        summary.Visible = !show;
                        toggle.Text = T(show ? "Summary" : "Full report");
                    }
                    if (show) preview.Focus();
                    else summary.SelectNextControl(null, true, true, true, false);
                };
                if (summary != null) {
                    content.Controls.Add(summary);
                    raw.Visible = false;
                    toggle = new BridgeButton("Full report", false) { Width = 122 };
                    toggle.Click += (sender, args) => showRaw(!raw.Visible);
                    buttons.Controls.Add(toggle);
                }
                var copy = new BridgeButton("Copy profile", true) { Width = 142 };
                copy.Click += (sender, args) =>
                {
                    try
                    {
                        Clipboard.SetText(preview.Text, TextDataFormat.UnicodeText);
                        heading.Text = T("Profile copied to clipboard");
                    }
                    catch (System.Runtime.InteropServices.ExternalException)
                    {
                        heading.Text = T("Clipboard busy. Press Ctrl+A, then Ctrl+C to copy.");
                        showRaw(true);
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
                var exportZip = new BridgeButton("Export debug zip", false) { Width = 148 };
                exportZip.Click += (sender, args) =>
                {
                    try
                    {
                        string compatText = profiling
                            ? (lastLaunch != null && lastLaunch.Matches(root) ? lastLaunch : CurrentReport(root)).Build()
                            : preview.Text;
                        string zipPath = CompatibilityReport.ExportDebugBundle(root, compatText);
                        heading.Text = F("Saved {0}", Path.GetFileName(zipPath));
                        Process.Start(new ProcessStartInfo("explorer.exe", "/select,\"" + zipPath + "\"") { UseShellExecute = true });
                    }
                    catch (Exception ex)
                    {
                        MessageBox.Show(dialog, ex.Message, T("Could not export debug bundle"), MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    }
                };
                tips.SetToolTip(exportZip, "Bundle compatibility report, full loaded.tsv, dev-debug.log, crash dumps, and pzrbak.log into one zip for Discord or GitHub.");
                buttons.Controls.Add(exportZip);

                var open = new BridgeButton("Open log folder", false) { Width = 148 };
                open.Click += (sender, args) => OpenReportTarget(dialog, folder);
                buttons.Controls.Add(open);
            }
            dialog.CancelButton = close;
            dialog.Controls.Add(content);
            dialog.Controls.Add(buttons);
            dialog.Controls.Add(notice);
            dialog.Controls.Add(heading);
            BridgeText.Apply(dialog, tips);
            dialog.Shown += (sender, args) =>
            {
                if (summary != null) {
                    summary.SelectNextControl(null, true, true, true, false);
                    return;
                }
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
                MessageBox.Show(dialog, error.Message + Environment.NewLine + target, T("Could not open link or folder"));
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
                    launchLog.Record(ShowReport(text));
                    reportTimer.Interval = 2000;
                }
                if (game.HasExited)
                {
                    string exited = ready ? "PZ: RE exited." : "PZ: RE exited before reporting mod startup.";
                    launchLog.Record(exited + " Exit code " + game.ExitCode + ".");
                    if (!ready || game.ExitCode != 0)
                        status.Text = T(exited) + " " + F("Exit code {0}.", game.ExitCode) + " " + T("Click Copy logs for details.");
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

        private string ShowReport(string text)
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
                        files.Add(T("The game opened the baked item list."));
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
            status.Text = F("{0} Lua script(s) and {1} Java plugin(s) started.", luaOk, javaOk) +
                (failures == 0 ? "" : " " + F("{0} startup error(s).", failures)) +
                (javaSkipped == 0 ? "" : " " + F("{0} Java archive(s) skipped.", javaSkipped));
            details.Text = files.Count + problems.Count == 0 ? T("The fork reported a clean mod startup.") :
                string.Join(Environment.NewLine, files.Concat(problems));
            return luaOk + " Lua script(s) and " + javaOk + " Java plugin(s) started." +
                (failures == 0 ? "" : " " + failures + " startup error(s).") +
                (javaSkipped == 0 ? "" : " " + javaSkipped + " Java archive(s) skipped.");
        }

        private async Task RefreshList()
        {
            grid.EndEdit();
            await Work(T("Reading Workshop and local mods..."), async () =>
            {
                string root = await FindFork();
                string[] selected = CurrentSelection(root);
                if (selected == null)
                {
                    if (root.Length == 0)
                    {
                        selected = new string[0];
                        replaceNativeUi.Checked = false;
                        classicVanillaUi.Checked = false;
                    }
                    else
                    {
                        var runtime = new ForkRuntime(new ForkInstall(root));
                        selected = await Task.Run(() => runtime.SelectedMods());
                        replaceNativeUi.Checked = await Task.Run(() => runtime.SelectedModUi());
                        classicVanillaUi.Checked = await Task.Run(() => runtime.SelectedClassicUi());
                        language.SelectedIndex = Array.IndexOf(StockTranslations.Codes, await Task.Run(() => runtime.SelectedLanguage()));
                    }
                }
                Catalog catalog = await Scan();
                Fill(catalog, selected, root);
                scanStatus = () => F("{0} mods found.", catalog.Mods.Count) + (root.Length == 0
                    ? " " + T("Browse to the folder that contains pz.exe.")
                    : catalog.Warnings.Count == 0 ? "" : " " + F("{0} scan warning(s).", catalog.Warnings.Count));
                return shownScanStatus = scanStatus();
            });
        }

        private void Fill(Catalog catalog, string[] selected, string root, bool ordered = false)
        {
            this.catalog = catalog;
            var available = new HashSet<string>(catalog.Mods.Where(m => TryMod(m) && (m.RuntimeBlocker == null || forced.Contains(m.Id))).Select(m => m.Id));
            var resolved = catalog.Resolve(selected.Where(available.Contains), TryMod, true);
            var missing = selected.Where(id => !available.Contains(id)).ToArray();
            updating = true;
            modRows.Clear();
            grid.Rows.Clear();
            foreach (var mod in ordered ? resolved.Concat(catalog.Mods.Except(resolved)) : catalog.Mods)
            {
                bool allowed = available.Contains(mod.Id);
                int index = grid.Rows.Add(false, null, mod.Name, CompatibilityLabel(mod), SourceLabel(mod));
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
            UpdateSandboxButtonLabel(root);
            if (missing.Length > 0)
                details.Text = T("Selection unavailable with these scan settings.") + " " + string.Join(", ", missing);
            tips.SetToolTip(status, string.Join(Environment.NewLine, catalog.Warnings.Take(8)));
        }

        private async Task Restore()
        {
            await Work(T("Clearing the runtime profile..."), async () =>
            {
                StopWatchingReport();
                string root = await FindFork();
                await Task.Run(() => new ForkRuntime(new ForkInstall(root)).ClearProfile());
                string result = T("Cleared the runtime profile. The game will start without these mods.");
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
                status.Text = busyMessage + " " + T("Still working.");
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
                status.Text = T(error.Message);
                details.Text = T(error.Message);
                if (launching)
                {
                    lastLaunch = CurrentReport(ReportRoot());
                    lastLaunch.Record("Launch failed - " + error.Message);
                }
            }
            finally
            {
                bakeProgressHost.Visible = false;
                bakeProgressBar.SetProgress(null);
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
            devDebug.Enabled = !value;
            viewProfile.Enabled = !value;
            includeLocal.Enabled = !value;
            replaceNativeUi.Enabled = !value;
            classicVanillaUi.Enabled = !value;
            safeVulkan.Enabled = !value;
            olderGpu.Enabled = !value;
            version.Enabled = !value;
            fork.ReadOnly = value;
            grid.Enabled = !value;
            search.Enabled = !value;
            selectedOnly.Enabled = !value;
            presetBox.Enabled = !value;
            savePreset.Enabled = !value;
            deletePreset.Enabled = !value && presetBox.SelectedIndex > 0;
            exportList.Enabled = !value;
            importList.Enabled = !value;
            sandboxBtn.Enabled = !value;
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

        private sealed class BridgeCheckBox : CheckBox
        {
            protected override void OnPaint(PaintEventArgs e)
            {
                if (Enabled)
                {
                    base.OnPaint(e);
                    return;
                }
                Color bgColor = (Parent != null && Parent.BackColor.A == 255) ? Parent.BackColor : Panel;
                using (var bg = new SolidBrush(bgColor))
                    e.Graphics.FillRectangle(bg, ClientRectangle);
                int box = 13;
                int y = (Height - box) / 2;
                var boxRect = new Rectangle(1, y, box, box);
                using (var fill = new SolidBrush(Field))
                using (var border = new Pen(ControlEdge, 1))
                {
                    e.Graphics.FillRectangle(fill, boxRect);
                    e.Graphics.DrawRectangle(border, boxRect);
                }
                if (Checked)
                {
                    using (var check = new Pen(Muted, 2))
                    {
                        e.Graphics.DrawLine(check, 4, y + 6, 6, y + 9);
                        e.Graphics.DrawLine(check, 6, y + 9, 11, y + 3);
                    }
                }
                var textRect = new Rectangle(box + 5, 0, Width - box - 4, Height);
                TextRenderer.DrawText(e.Graphics, Text, Font, textRect, Muted,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.NoPadding);
            }
        }

        private sealed class BridgeButton : Button
        {
            private readonly bool primary;

            internal BridgeButton(string text, bool primary)
            {
                this.primary = primary;
                Text = text;
                Height = 36;
                Width = 108;
                FlatStyle = FlatStyle.Flat;
                FlatAppearance.BorderSize = 1;
                FlatAppearance.BorderColor = primary ? AccentBright : ControlEdge;
                FlatAppearance.MouseOverBackColor = primary ? AccentBright : RaisedHover;
                FlatAppearance.MouseDownBackColor = primary ? AccentPressed : Chosen;
                Cursor = Cursors.Hand;
                Margin = new Padding(0, 0, 8, 0);
                UseVisualStyleBackColor = false;
                Font = new Font("Segoe UI", 9.5f, primary ? FontStyle.Bold : FontStyle.Regular);
                PaintFace(true);
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var r = ClientRectangle;
                Color fill = !Enabled ? Field : BackColor;
                Color border = !Enabled ? Line : FlatAppearance.BorderColor;
                using (var bg = new SolidBrush(fill))
                    e.Graphics.FillRectangle(bg, r);
                using (var pen = new Pen(border, 1))
                    e.Graphics.DrawRectangle(pen, 0, 0, Width - 1, Height - 1);
                if (primary && Enabled)
                {
                    using (var hi = new Pen(Color.FromArgb(60, 255, 255, 255), 1))
                        e.Graphics.DrawLine(hi, 1, 1, Width - 2, 1);
                }
                TextRenderer.DrawText(e.Graphics, Text, Font, r, Enabled ? Paper : Muted,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
                if (Focused && ShowFocusCues)
                    using (var pen = new Pen(primary ? Paper : AccentBright, 2))
                        e.Graphics.DrawRectangle(pen, 2, 2, Width - 5, Height - 5);
            }

            protected override void OnMouseEnter(EventArgs e)
            {
                base.OnMouseEnter(e);
                if (Enabled) { BackColor = primary ? AccentBright : RaisedHover; Invalidate(); }
            }

            protected override void OnMouseLeave(EventArgs e)
            {
                base.OnMouseLeave(e);
                PaintFace(Enabled);
                Invalidate();
            }

            protected override void OnMouseDown(MouseEventArgs mevent)
            {
                base.OnMouseDown(mevent);
                if (Enabled) { BackColor = primary ? AccentPressed : Chosen; Invalidate(); }
            }

            protected override void OnMouseUp(MouseEventArgs mevent)
            {
                base.OnMouseUp(mevent);
                if (Enabled) { BackColor = ClientRectangle.Contains(mevent.Location) ? (primary ? AccentBright : RaisedHover) : (primary ? Accent : Raised); Invalidate(); }
            }

            protected override void OnEnabledChanged(EventArgs e)
            {
                base.OnEnabledChanged(e);
                PaintFace(Enabled);
            }

            private void PaintFace(bool enabled)
            {
                ForeColor = !enabled ? Muted : Paper;
                BackColor = !enabled ? Field : primary ? Accent : Raised;
                FlatAppearance.BorderColor = !enabled ? Line : primary ? AccentBright : ControlEdge;
            }
        }

        private sealed class BridgeProgressBar : Control
        {
            private double? fraction;
            private int pulseOffset;
            private readonly Timer pulseTimer;

            internal BridgeProgressBar()
            {
                DoubleBuffered = true;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer, true);
                pulseTimer = new Timer { Interval = 45 };
                pulseTimer.Tick += (s, e) =>
                {
                    if (!Visible || fraction.HasValue) { pulseTimer.Stop(); return; }
                    pulseOffset = (pulseOffset + 5) % Math.Max(1, Width + 80);
                    Invalidate();
                };
            }

            internal void SetProgress(double? value)
            {
                fraction = value.HasValue ? Math.Max(0.0, Math.Min(1.0, value.Value)) : (double?)null;
                if (!fraction.HasValue && Visible)
                {
                    if (!pulseTimer.Enabled) pulseTimer.Start();
                }
                else
                {
                    if (pulseTimer.Enabled) pulseTimer.Stop();
                }
                Invalidate();
            }

            protected override void OnVisibleChanged(EventArgs e)
            {
                base.OnVisibleChanged(e);
                if (Visible && !fraction.HasValue) pulseTimer.Start();
                else if (!Visible && pulseTimer.Enabled) pulseTimer.Stop();
            }

            protected override void Dispose(bool disposing)
            {
                if (disposing) pulseTimer.Dispose();
                base.Dispose(disposing);
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                var rect = new Rectangle(0, 0, Math.Max(1, Width - 1), Math.Max(1, Height - 1));
                using (var bg = new SolidBrush(Field))
                    g.FillRectangle(bg, rect);

                if (fraction.HasValue)
                {
                    int fillW = (int)Math.Round((rect.Width - 2) * fraction.Value);
                    if (fillW > 0)
                    {
                        using (var fill = new SolidBrush(Accent))
                            g.FillRectangle(fill, rect.X + 1, rect.Y + 1, fillW, Math.Max(1, rect.Height - 1));
                    }
                    string pct = ((int)Math.Round(fraction.Value * 100.0)) + "%";
                    TextRenderer.DrawText(g, pct, Font, rect, Paper,
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine);
                }
                else
                {
                    int barW = Math.Max(36, rect.Width / 3);
                    int x = pulseOffset - barW;
                    var seg = Rectangle.Intersect(new Rectangle(rect.X + 1, rect.Y + 1, Math.Max(1, rect.Width - 1), Math.Max(1, rect.Height - 1)),
                        new Rectangle(x, rect.Y + 1, barW, Math.Max(1, rect.Height - 1)));
                    if (seg.Width > 0)
                    {
                        using (var fill = new SolidBrush(Accent))
                            g.FillRectangle(fill, seg);
                    }
                }

                using (var border = new Pen(Line))
                    g.DrawRectangle(border, rect);
            }
        }
    }
}
