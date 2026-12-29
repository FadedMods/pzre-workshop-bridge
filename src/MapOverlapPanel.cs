using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    /// <summary>
    /// Interactive Map Overlap Inspector & Pre-Render Preview tab for Workshop Bridge.
    /// Visualizes all custom cells across enabled map mods, highlights shared cells and
    /// true 8x8 chunk conflicts, lets users choose per-cell overlap resolution, and
    /// live-renders the resulting merged terrain/buildings before launching PZ:RE.
    /// </summary>
    internal sealed class MapOverlapPanel : Panel
    {
        private static readonly Color Ink = Color.FromArgb(11, 12, 14);
        private static readonly Color PanelBg = Color.FromArgb(19, 21, 26);
        private static readonly Color FieldBg = Color.FromArgb(15, 17, 22);
        private static readonly Color Line = Color.FromArgb(39, 44, 54);
        private static readonly Color Paper = Color.FromArgb(242, 239, 233);
        private static readonly Color Muted = Color.FromArgb(157, 165, 178);
        private static readonly Color Accent = Color.FromArgb(200, 35, 44);
        private static readonly Color Amber = Color.FromArgb(232, 168, 73);
        private static readonly Color Teal = Color.FromArgb(62, 152, 168);

        private static readonly Color[] ModTintPalette = new[]
        {
            Color.FromArgb(100, 42, 157, 143),  // Mod 1: teal
            Color.FromArgb(100, 233, 196, 106), // Mod 2: gold
            Color.FromArgb(100, 147, 112, 219), // Mod 3: violet
            Color.FromArgb(100, 86, 171, 226),  // Mod 4: sky
            Color.FromArgb(100, 244, 162, 97),  // Mod 5: orange
        };

        private sealed class CellEntry
        {
            internal string Key;
            internal int X;
            internal int Y;
            internal List<CellMerger.CellLayerInput> Layers;
            internal bool IsShared { get { return Layers != null && Layers.Count >= 2; } }
            internal bool Analyzed;
            internal int ConflictChunks;
        }

        private sealed class BufferedCanvas : Panel
        {
            internal BufferedCanvas()
            {
                DoubleBuffered = true;
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer, true);
            }
        }

        private readonly Label summaryLabel = new Label
        {
            AutoSize = true, ForeColor = Paper, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold),
            Anchor = AnchorStyles.Left
        };
        private readonly CheckBox sharedOnlyCheck = new CheckBox
        {
            Text = "Shared cells only", AutoSize = true, ForeColor = Paper, Anchor = AnchorStyles.Left
        };
        private readonly ComboBox baseWorldCombo = new ComboBox
        {
            DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, Width = 205,
            BackColor = FieldBg, ForeColor = Paper, Anchor = AnchorStyles.Left
        };
        private readonly Button rescanBtn = new Button
        {
            Text = "Rescan", FlatStyle = FlatStyle.Flat, Width = 86, Height = 28,
            BackColor = Color.FromArgb(28, 32, 40), ForeColor = Paper
        };
        private readonly Button resetPoliciesBtn = new Button
        {
            Text = "Reset overrides", FlatStyle = FlatStyle.Flat, Width = 122, Height = 28,
            BackColor = Color.FromArgb(28, 32, 40), ForeColor = Paper
        };

        private readonly BufferedCanvas gridCanvas = new BufferedCanvas { Dock = DockStyle.Fill, BackColor = FieldBg };
        private readonly BufferedCanvas previewCanvas = new BufferedCanvas { Dock = DockStyle.Fill, BackColor = FieldBg };

        private readonly Label cellTitle = new Label
        {
            Dock = DockStyle.Top, Height = 28, ForeColor = Paper,
            Font = new Font("Segoe UI", 10.5f, FontStyle.Bold), TextAlign = ContentAlignment.MiddleLeft,
            Text = "Select a cell to inspect"
        };
        private readonly ComboBox policyCombo = new ComboBox
        {
            Dock = DockStyle.Top, DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat,
            BackColor = FieldBg, ForeColor = Paper, Enabled = false
        };
        private readonly CheckBox overlayCheck = new CheckBox
        {
            Text = "Map ownership tint", AutoSize = true, ForeColor = Paper, Checked = true
        };
        private readonly CheckBox chunkGridCheck = new CheckBox
        {
            Text = "8x8 chunk grid", AutoSize = true, ForeColor = Paper, Checked = true
        };
        private readonly Label statsLabel = new Label
        {
            Dock = DockStyle.Bottom, Height = 92, ForeColor = Muted,
            Font = new Font("Segoe UI", 8.8f), TextAlign = ContentAlignment.TopLeft,
            Text = "Click any cell on the left grid to pre-render its merged terrain, buildings, and chunk boundaries."
        };

        private List<CellEntry> allCells = new List<CellEntry>();
        private Dictionary<string, CellMerger.MapOverlapPolicy> policies = new Dictionary<string, CellMerger.MapOverlapPolicy>(StringComparer.OrdinalIgnoreCase);
        private string stockMuldraughDir = "";
        private CellEntry selectedCell;
        private CellEntry hoveredCell;
        private CellMerger.CellPreviewResult currentPreview;
        private bool updatingCombo;

        // Grid pan/zoom state
        private float gridZoom = 14f;
        private float gridPanX = 0f;
        private float gridPanY = 0f;
        private bool draggingGrid;
        private Point dragStart;
        private float panStartX, panStartY;

        private readonly List<Tuple<CellMerger.OverlapMode, string>> comboItems = new List<Tuple<CellMerger.OverlapMode, string>>();

        private static readonly string[] BaseWorldLabels = {
            "Base: Auto (from map.info)",
            "Base: Overlay on Vanilla KY",
            "Base: Standalone (Hide Vanilla)"
        };
        private int mapCount;

        internal event Action RescanRequested;

        // The window has already translated the fixed labels; this rebuilds the text made from map data.
        internal void ApplyLanguage()
        {
            for (int i = 0; i < BaseWorldLabels.Length; i++)
                baseWorldCombo.Items[i] = BridgeText.T(BaseWorldLabels[i]);
            baseWorldCombo.Width = Math.Max(baseWorldCombo.Width, BaseWorldLabels.Max(label =>
                TextRenderer.MeasureText(BridgeText.T(label), baseWorldCombo.Font).Width) + 26);
            if (mapsRead) ShowSummary();
            if (selectedCell != null) SelectCell(selectedCell);
        }

        private bool mapsRead;

        private void ShowSummary()
        {
            if (mapCount < 0)
            {
                summaryLabel.Text = BridgeText.T("No map mods selected.");
                return;
            }
            summaryLabel.Text = BridgeText.F("{0} map(s)  •  {1} custom cell(s)  •  {2} shared cell(s)",
                mapCount, allCells.Count, allCells.Count(cell => cell.IsShared));
            if (allCells.Count == 0)
            {
                cellTitle.Text = BridgeText.T("No custom map cells in current mod selection");
                statsLabel.Text = BridgeText.T("Enable one or more map mods on the Mods tab, then click Rescan.");
            }
        }

        internal MapOverlapPanel()
        {
            Dock = DockStyle.Fill;
            BackColor = Ink;
            Padding = new Padding(18, 12, 18, 12);

            rescanBtn.FlatAppearance.BorderColor = Line;
            resetPoliciesBtn.FlatAppearance.BorderColor = Line;

            // Top bar
            baseWorldCombo.Items.AddRange(BaseWorldLabels);
            baseWorldCombo.SelectedIndex = (int)CellMerger.LoadBaseWorldMode();
            baseWorldCombo.SelectedIndexChanged += (s, e) =>
            {
                if (baseWorldCombo.SelectedIndex >= 0 && baseWorldCombo.SelectedIndex <= 2)
                    CellMerger.SaveBaseWorldMode((CellMerger.BaseWorldMode)baseWorldCombo.SelectedIndex);
            };

            var topBar = new TableLayoutPanel
            {
                Dock = DockStyle.Top, Height = 38, ColumnCount = 5, BackColor = PanelBg,
                Padding = new Padding(10, 4, 10, 4)
            };
            topBar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            topBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            topBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            topBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            topBar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            topBar.Controls.Add(summaryLabel, 0, 0);
            topBar.Controls.Add(baseWorldCombo, 1, 0);
            topBar.Controls.Add(sharedOnlyCheck, 2, 0);
            topBar.Controls.Add(resetPoliciesBtn, 3, 0);
            topBar.Controls.Add(rescanBtn, 4, 0);

            // Split workspace: Left = Cell Grid, Right = Pre-Rendered Chunk Inspector
            var split = new SplitContainer
            {
                Dock = DockStyle.Fill, Orientation = Orientation.Vertical,
                BackColor = Line, SplitterWidth = 4
            };
            split.Panel1.BackColor = FieldBg;
            split.Panel2.BackColor = PanelBg;
            split.Panel2.Padding = new Padding(12);

            var gridLegend = new Label
            {
                Dock = DockStyle.Bottom, Height = 26, BackColor = PanelBg, ForeColor = Muted,
                Font = new Font("Segoe UI", 8.5f), TextAlign = ContentAlignment.MiddleLeft,
                Padding = new Padding(8, 0, 8, 0),
                Text = "Scroll = Zoom | Drag = Pan | Click = Inspect   •   Teal = Single Map   •   Amber = Shared (Auto-Merge)   •   Red = Chunk Conflicts"
            };
            split.Panel1.Controls.Add(gridCanvas);
            split.Panel1.Controls.Add(gridLegend);

            // Right side controls
            var toggleBar = new FlowLayoutPanel
            {
                Dock = DockStyle.Top, Height = 28, BackColor = PanelBg, WrapContents = false,
                Padding = new Padding(0, 4, 0, 0)
            };
            toggleBar.Controls.Add(overlayCheck);
            toggleBar.Controls.Add(chunkGridCheck);

            var modeCaption = new Label
            {
                Dock = DockStyle.Top, Height = 20, ForeColor = Muted,
                Font = new Font("Segoe UI", 8f, FontStyle.Bold), Text = "OVERLAP RESOLUTION"
            };

            var previewHolder = new Panel
            {
                Dock = DockStyle.Fill, BackColor = FieldBg, Padding = new Padding(1)
            };
            previewHolder.Controls.Add(previewCanvas);

            split.Panel2.Controls.Add(previewHolder);
            split.Panel2.Controls.Add(statsLabel);
            split.Panel2.Controls.Add(toggleBar);
            split.Panel2.Controls.Add(policyCombo);
            split.Panel2.Controls.Add(modeCaption);
            split.Panel2.Controls.Add(cellTitle);

            Controls.Add(split);
            Controls.Add(topBar);

            HandleCreated += (s, e) =>
            {
                try { split.SplitterDistance = Math.Max(360, (int)(Width * 0.52)); } catch { }
            };
            Resize += (s, e) =>
            {
                if (Width > 700 && split.SplitterDistance < 280)
                    try { split.SplitterDistance = (int)(Width * 0.52); } catch { }
            };

            // Wire events
            sharedOnlyCheck.CheckedChanged += (s, e) => gridCanvas.Invalidate();
            overlayCheck.CheckedChanged += (s, e) => previewCanvas.Invalidate();
            chunkGridCheck.CheckedChanged += (s, e) => previewCanvas.Invalidate();
            rescanBtn.Click += (s, e) => { var h = RescanRequested; if (h != null) h(); };
            resetPoliciesBtn.Click += (s, e) =>
            {
                policies.Clear();
                CellMerger.SavePolicies(policies);
                if (selectedCell != null) SelectCell(selectedCell);
                gridCanvas.Invalidate();
            };

            policyCombo.SelectedIndexChanged += (s, e) =>
            {
                if (updatingCombo || selectedCell == null || policyCombo.SelectedIndex < 0 || policyCombo.SelectedIndex >= comboItems.Count)
                    return;
                var choice = comboItems[policyCombo.SelectedIndex];
                if (choice.Item1 == CellMerger.OverlapMode.AutoMerge)
                    policies.Remove(selectedCell.Key);
                else
                    policies[selectedCell.Key] = new CellMerger.MapOverlapPolicy { Mode = choice.Item1, PreferredMod = choice.Item2 };
                CellMerger.SavePolicies(policies);
                RenderSelectedCell();
                gridCanvas.Invalidate();
            };

            gridCanvas.Paint += PaintGrid;
            gridCanvas.MouseWheel += (s, e) =>
            {
                float oldZoom = gridZoom;
                gridZoom = Math.Max(4f, Math.Min(64f, gridZoom * (e.Delta > 0 ? 1.18f : 0.85f)));
                float factor = gridZoom / oldZoom;
                gridPanX = e.X - (e.X - gridPanX) * factor;
                gridPanY = e.Y - (e.Y - gridPanY) * factor;
                gridCanvas.Invalidate();
            };
            gridCanvas.MouseDown += (s, e) =>
            {
                if (e.Button == MouseButtons.Left)
                {
                    draggingGrid = true;
                    dragStart = e.Location;
                    panStartX = gridPanX;
                    panStartY = gridPanY;
                }
            };
            gridCanvas.MouseMove += (s, e) =>
            {
                if (draggingGrid)
                {
                    gridPanX = panStartX + (e.X - dragStart.X);
                    gridPanY = panStartY + (e.Y - dragStart.Y);
                    gridCanvas.Invalidate();
                    return;
                }
                var hit = HitTestGrid(e.Location);
                if (hit != hoveredCell)
                {
                    hoveredCell = hit;
                    gridCanvas.Invalidate();
                }
            };
            gridCanvas.MouseUp += (s, e) =>
            {
                if (draggingGrid)
                {
                    draggingGrid = false;
                    int dx = Math.Abs(e.X - dragStart.X);
                    int dy = Math.Abs(e.Y - dragStart.Y);
                    if (dx <= 4 && dy <= 4)
                    {
                        var hit = HitTestGrid(e.Location);
                        if (hit != null)
                            SelectCell(hit);
                    }
                }
            };

            previewCanvas.Paint += PaintPreview;
        }

        internal int RefreshMaps(Catalog catalog, WorkshopMod[] resolved)
        {
            policies = CellMerger.LoadPolicies();
            allCells.Clear();
            selectedCell = null;
            hoveredCell = null;
            DisposePreview();

            stockMuldraughDir = "";
            if (catalog != null)
            {
                string media = catalog.StockFolders().Select(f => Path.Combine(f, "media")).FirstOrDefault(Directory.Exists);
                if (!string.IsNullOrEmpty(media))
                    stockMuldraughDir = Path.Combine(media, "maps", "Muldraugh, KY");
            }

            if (resolved == null || resolved.Length == 0)
            {
                mapsRead = true;
                mapCount = -1;
                ShowSummary();
                gridCanvas.Invalidate();
                previewCanvas.Invalidate();
                return 0;
            }

            var maps = MapBake.DiscoverMaps(resolved);
            List<string> cd;
            var byCell = MapBake.GroupCellLayers(maps, out cd);

            int sharedCount = 0;
            foreach (var kv in byCell)
            {
                string[] parts = kv.Key.Split('_');
                int cx, cy;
                if (parts.Length != 2 || !int.TryParse(parts[0], out cx) || !int.TryParse(parts[1], out cy))
                    continue;
                var entry = new CellEntry { Key = kv.Key, X = cx, Y = cy, Layers = kv.Value };
                if (entry.IsShared) sharedCount++;
                allCells.Add(entry);
            }

            mapsRead = true;
            mapCount = maps.Count;
            ShowSummary();
            CenterGrid();

            // Auto-select first shared cell (or first custom cell) for instant visual feedback.
            var first = allCells.FirstOrDefault(c => c.IsShared) ?? allCells.FirstOrDefault();
            if (first != null)
                SelectCell(first);
            else
            {
                policyCombo.Items.Clear();
                policyCombo.Enabled = false;
            }

            gridCanvas.Invalidate();
            return sharedCount;
        }

        private void CenterGrid()
        {
            if (allCells.Count == 0) return;
            int minX = allCells.Min(c => c.X), maxX = allCells.Max(c => c.X);
            int minY = allCells.Min(c => c.Y), maxY = allCells.Max(c => c.Y);
            float spanX = Math.Max(1, maxX - minX + 1);
            float spanY = Math.Max(1, maxY - minY + 1);
            int w = Math.Max(300, gridCanvas.ClientSize.Width);
            int h = Math.Max(300, gridCanvas.ClientSize.Height);
            gridZoom = Math.Max(6f, Math.Min(36f, Math.Min((w - 60f) / spanX, (h - 60f) / spanY)));
            float midX = (minX + maxX + 1) * 0.5f;
            float midY = (minY + maxY + 1) * 0.5f;
            gridPanX = w * 0.5f - midX * gridZoom;
            gridPanY = h * 0.5f - midY * gridZoom;
        }

        private CellEntry HitTestGrid(Point pt)
        {
            if (allCells.Count == 0 || gridZoom <= 0.1f) return null;
            int cx = (int)Math.Floor((pt.X - gridPanX) / gridZoom);
            int cy = (int)Math.Floor((pt.Y - gridPanY) / gridZoom);
            bool onlyShared = sharedOnlyCheck.Checked;
            foreach (var c in allCells)
            {
                if (onlyShared && !c.IsShared) continue;
                if (c.X == cx && c.Y == cy) return c;
            }
            return null;
        }

        private void SelectCell(CellEntry cell)
        {
            selectedCell = cell;
            cellTitle.Text = BridgeText.F("Cell {0}", cell.Key) + "  (" + (cell.IsShared ? BridgeText.F("SHARED — {0} maps", cell.Layers.Count) : cell.Layers[0].ModId) + ")";

            updatingCombo = true;
            policyCombo.Items.Clear();
            comboItems.Clear();
            if (cell.IsShared)
            {
                policyCombo.Enabled = true;
                comboItems.Add(Tuple.Create(CellMerger.OverlapMode.AutoMerge, ""));
                policyCombo.Items.Add(BridgeText.T("Auto — Chunk-Level Merge (Recommended)"));
                foreach (var layer in cell.Layers)
                {
                    comboItems.Add(Tuple.Create(CellMerger.OverlapMode.PreferOnConflict, layer.ModId));
                    policyCombo.Items.Add(BridgeText.F("Chunk Merge — Prefer {0} on conflicts", layer.ModId));
                }
                foreach (var layer in cell.Layers)
                {
                    comboItems.Add(Tuple.Create(CellMerger.OverlapMode.ForceWholeCell, layer.ModId));
                    policyCombo.Items.Add(BridgeText.F("Whole Cell — Use {0} only", layer.ModId));
                }

                CellMerger.MapOverlapPolicy active;
                policies.TryGetValue(cell.Key, out active);
                int selIdx = 0;
                if (active != null && active.Mode != CellMerger.OverlapMode.AutoMerge)
                {
                    for (int i = 0; i < comboItems.Count; i++)
                    {
                        if (comboItems[i].Item1 == active.Mode &&
                            string.Equals(comboItems[i].Item2, active.PreferredMod, StringComparison.OrdinalIgnoreCase))
                        {
                            selIdx = i;
                            break;
                        }
                    }
                }
                policyCombo.SelectedIndex = selIdx;
            }
            else
            {
                policyCombo.Enabled = false;
                policyCombo.Items.Add(BridgeText.T("Single-map cell (no overlap)"));
                policyCombo.SelectedIndex = 0;
            }
            updatingCombo = false;

            RenderSelectedCell();
            gridCanvas.Invalidate();
        }

        private void RenderSelectedCell()
        {
            DisposePreview();
            if (selectedCell == null)
            {
                previewCanvas.Invalidate();
                return;
            }

            string vanH = string.IsNullOrEmpty(stockMuldraughDir) ? null : Path.Combine(stockMuldraughDir, selectedCell.Key + ".lotheader");
            string vanP = string.IsNullOrEmpty(stockMuldraughDir) ? null : Path.Combine(stockMuldraughDir, "world_" + selectedCell.Key + ".lotpack");
            CellMerger.MapOverlapPolicy policy;
            policies.TryGetValue(selectedCell.Key, out policy);

            currentPreview = CellMerger.AnalyzeAndPreviewCell(vanH, vanP, selectedCell.Layers, policy);
            if (currentPreview == null)
            {
                statsLabel.Text = BridgeText.F("Could not decode cell {0} (missing .lotheader/.lotpack or unsupported grid).", selectedCell.Key);
                previewCanvas.Invalidate();
                return;
            }

            selectedCell.Analyzed = true;
            selectedCell.ConflictChunks = currentPreview.Stats.ConflictChunks;

            var st = currentPreview.Stats;
            string modBreakdown = string.Join("   |   ", st.ChunksByMod.Select(kv => kv.Key + ": " + kv.Value));
            string conflictNote = st.ConflictChunks > 0
                ? BridgeText.F("True 8x8 chunk conflicts: {0} (highlighted in red)", st.ConflictChunks)
                : BridgeText.T(selectedCell.IsShared ? "0 chunk conflicts — disjoint areas merge cleanly!" : "Single-map cell.");
            statsLabel.Text =
                BridgeText.F("Grid: {0}x{0} chunks ({1}x{2} tiles)   •   Vanilla preserved: {3}",
                    currentPreview.ChunksPerSide, currentPreview.ChunkW, currentPreview.ChunkH, st.VanillaChunks) + "\r\n" +
                conflictNote + "\r\n" +
                (string.IsNullOrEmpty(modBreakdown) ? "" : modBreakdown);

            previewCanvas.Invalidate();
        }

        private void PaintGrid(object sender, PaintEventArgs e)
        {
            var g = e.Graphics;
            g.Clear(FieldBg);
            var r = gridCanvas.ClientRectangle;

            // Subtle background grid
            if (gridZoom >= 8f)
            {
                using (var gridPen = new Pen(Color.FromArgb(24, 28, 36)))
                {
                    int x0 = (int)Math.Floor(-gridPanX / gridZoom);
                    int x1 = (int)Math.Ceiling((r.Width - gridPanX) / gridZoom);
                    int y0 = (int)Math.Floor(-gridPanY / gridZoom);
                    int y1 = (int)Math.Ceiling((r.Height - gridPanY) / gridZoom);
                    for (int x = x0; x <= x1; x++)
                    {
                        float sx = gridPanX + x * gridZoom;
                        g.DrawLine(gridPen, sx, 0, sx, r.Height);
                    }
                    for (int y = y0; y <= y1; y++)
                    {
                        float sy = gridPanY + y * gridZoom;
                        g.DrawLine(gridPen, 0, sy, r.Width, sy);
                    }
                }
            }

            bool onlyShared = sharedOnlyCheck.Checked;
            using (var singleBrush = new SolidBrush(Color.FromArgb(180, Teal)))
            using (var sharedBrush = new SolidBrush(Color.FromArgb(215, Amber)))
            using (var conflictBrush = new SolidBrush(Color.FromArgb(225, Accent)))
            using (var borderPen = new Pen(Color.FromArgb(12, 14, 18)))
            using (var selPen = new Pen(Paper, 2f))
            using (var hovPen = new Pen(Color.FromArgb(180, Paper), 1.5f))
            {
                foreach (var c in allCells)
                {
                    if (onlyShared && !c.IsShared) continue;
                    float sx = gridPanX + c.X * gridZoom;
                    float sy = gridPanY + c.Y * gridZoom;
                    if (sx + gridZoom < 0 || sy + gridZoom < 0 || sx > r.Width || sy > r.Height) continue;

                    var rect = new RectangleF(sx, sy, gridZoom, gridZoom);
                    Brush fill = !c.IsShared ? singleBrush : (c.Analyzed && c.ConflictChunks > 0 ? conflictBrush : sharedBrush);
                    g.FillRectangle(fill, rect);
                    if (gridZoom >= 6f) g.DrawRectangle(borderPen, sx, sy, gridZoom, gridZoom);

                    if (c == selectedCell)
                        g.DrawRectangle(selPen, sx + 1, sy + 1, Math.Max(1, gridZoom - 2), Math.Max(1, gridZoom - 2));
                    else if (c == hoveredCell)
                        g.DrawRectangle(hovPen, sx + 1, sy + 1, Math.Max(1, gridZoom - 2), Math.Max(1, gridZoom - 2));
                }
            }

            if (hoveredCell != null)
            {
                string tip = BridgeText.F("Cell {0}", hoveredCell.Key) + "  (" + string.Join(" + ", hoveredCell.Layers.Select(l => l.ModId)) + ")";
                using (var bg = new SolidBrush(Color.FromArgb(220, 14, 16, 20)))
                    g.FillRectangle(bg, 8, 8, Math.Min(r.Width - 16, tip.Length * 7 + 16), 24);
                TextRenderer.DrawText(g, tip, Font, new Point(14, 11), Paper);
            }
        }

        private void PaintPreview(object sender, PaintEventArgs e)
        {
            var g = e.Graphics;
            g.Clear(FieldBg);
            if (currentPreview == null || currentPreview.TerrainBitmap == null)
            {
                TextRenderer.DrawText(g, BridgeText.T("No cell preview loaded."), Font, previewCanvas.ClientRectangle,
                    Muted, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
                return;
            }

            var r = previewCanvas.ClientRectangle;
            int side = Math.Max(32, Math.Min(r.Width, r.Height) - 16);
            int ox = (r.Width - side) / 2;
            int oy = (r.Height - side) / 2;
            var dest = new Rectangle(ox, oy, side, side);

            g.InterpolationMode = InterpolationMode.NearestNeighbor;
            g.PixelOffsetMode = PixelOffsetMode.Half;
            g.DrawImage(currentPreview.TerrainBitmap, dest);

            int cps = currentPreview.ChunksPerSide;
            float cellPx = (float)side / cps;

            if (overlayCheck.Checked && currentPreview.ChunkOwner != null)
            {
                var tintBrushes = new Brush[ModTintPalette.Length];
                for (int i = 0; i < ModTintPalette.Length; i++)
                    tintBrushes[i] = new SolidBrush(ModTintPalette[i]);
                using (var conflictPen = new Pen(Accent, 1.5f))
                using (var conflictFill = new SolidBrush(Color.FromArgb(95, Accent)))
                {
                    for (int cx = 0; cx < cps; cx++)
                    {
                        for (int cy = 0; cy < cps; cy++)
                        {
                            int ci = cx * cps + cy;
                            int own = currentPreview.ChunkOwner[ci];
                            bool conf = currentPreview.ChunkConflict != null && currentPreview.ChunkConflict[ci];
                            var cr = new RectangleF(ox + cx * cellPx, oy + cy * cellPx, cellPx, cellPx);
                            if (conf)
                            {
                                g.FillRectangle(conflictFill, cr);
                                g.DrawRectangle(conflictPen, cr.X, cr.Y, cr.Width, cr.Height);
                            }
                            else if (own > 0)
                            {
                                g.FillRectangle(tintBrushes[(own - 1) % tintBrushes.Length], cr);
                            }
                        }
                    }
                }
                foreach (var b in tintBrushes) b.Dispose();
            }

            if (chunkGridCheck.Checked)
            {
                using (var pen = new Pen(Color.FromArgb(55, 255, 255, 255)))
                {
                    for (int i = 0; i <= cps; i++)
                    {
                        float p = i * cellPx;
                        g.DrawLine(pen, ox + p, oy, ox + p, oy + side);
                        g.DrawLine(pen, ox, oy + p, ox + side, oy + p);
                    }
                }
            }

            using (var border = new Pen(Line))
                g.DrawRectangle(border, dest);
        }

        private void DisposePreview()
        {
            if (currentPreview != null && currentPreview.TerrainBitmap != null)
            {
                currentPreview.TerrainBitmap.Dispose();
                currentPreview.TerrainBitmap = null;
            }
            currentPreview = null;
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) DisposePreview();
            base.Dispose(disposing);
        }
    }
}
