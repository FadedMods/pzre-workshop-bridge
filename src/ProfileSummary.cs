using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    internal sealed partial class BridgeWindow
    {
        // Keep the native report as the single copy/export format. Older reports
        // have no API section, and startup-only reports open as plain text.
        private static Control ProfileSummary(string report)
        {
            var session = Regex.Match(report, @"(?m)^Gameplay +(\d+) frames +([\d.]+) FPS +(\d+) frames over 16.67 ms +(\d+) missed timings");
            var mean = Regex.Match(report, @"(?m)^Mean ms/frame +native play ([\d.]+) +bridge ([\d.]+) +Lua events ([\d.]+) +Lua UI ([\d.]+)");
            if (!session.Success || !mean.Success) return null;
            var table = new DataGridView {
                Dock = DockStyle.Fill, ReadOnly = true, RowHeadersVisible = false, MultiSelect = false,
                AllowUserToAddRows = false, AllowUserToDeleteRows = false, AllowUserToResizeRows = false,
                SelectionMode = DataGridViewSelectionMode.FullRowSelect, BorderStyle = BorderStyle.None,
                AccessibleName = "Gameplay timings by mod"
            };
            StyleGrid(table);
            table.Columns.Add(new DataGridViewTextBoxColumn {
                HeaderText = "Mod", MinimumWidth = 155, AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill, FillWeight = 39
            });
            AddMetric(table, "Avg ms", 164, "Mean time per gameplay frame. Bars compare each average to the highest one.", false);
            AddMetric(table, "Peak ms", 108, "Most time spent in this mod in a single frame.", false);
            AddMetric(table, "Frames ≥4 ms", 137, "Frames with at least four milliseconds of work by this mod.", true);
            AddMetric(table, "Query ms", 108, "Mean time per frame in VirtualQuery across bridge APIs. Included in Avg ms.", false);
            AddMetric(table, "Trait checks", 126, "Total hasTrait and CharacterTraits.get calls during gameplay.", true);
            table.Columns.Add(new DataGridViewTextBoxColumn {
                HeaderText = "Slowest callback", MinimumWidth = 220, AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill, FillWeight = 61
            });
            var mods = new Dictionary<string, DataGridViewRow>(StringComparer.Ordinal);
            double largest = 0;
            bool gameplay = false, api = false;
            var rowPattern = new Regex(@"^ *(\d+\.\d+) +(\d+\.\d+) +(\d+) +[\d.]+ +[\d.]+ +\d+ +(.+?)  \|  (.+)$");
            var apiPattern = new Regex(@"^ *(\d+\.\d+) +[\d.]+ +\d+ +(\d+) +(.+)$");
            using (var lines = new StringReader(report))
            {
                string line;
                while ((line = lines.ReadLine()) != null)
                {
                    if (line.StartsWith("STARTUP AND WORLD ENTRY", StringComparison.Ordinal)) break;
                    if (line.StartsWith("GAMEPLAY  |", StringComparison.Ordinal)) { gameplay = true; continue; }
                    if (line.StartsWith("GAMEPLAY API  |", StringComparison.Ordinal)) { api = true; continue; }
                    if (!gameplay) continue;
                    var match = (api ? apiPattern : rowPattern).Match(line);
                    if (!match.Success) continue;
                    var f = match.Groups;
                    double ms, peak;
                    long number;
                    if (!double.TryParse(f[1].Value, NumberStyles.AllowDecimalPoint, CultureInfo.InvariantCulture, out ms)) continue;
                    if (api)
                    {
                        DataGridViewRow row;
                        if (mods.TryGetValue(f[3].Value, out row) && long.TryParse(f[2].Value, out number)) {
                            row.Cells[4].Value = ms;
                            row.Cells[5].Value = number;
                        }
                    }
                    else if (double.TryParse(f[2].Value, NumberStyles.AllowDecimalPoint, CultureInfo.InvariantCulture, out peak)
                        && long.TryParse(f[3].Value, out number))
                    {
                        string name = f[4].Value;
                        largest = Math.Max(largest, ms);
                        int index = table.Rows.Add(name, ms, peak, number, 0d, 0L, f[5].Value);
                        mods[name] = table.Rows[index];
                        if (ms >= 4) table.Rows[index].Cells[1].Style.ForeColor = Accent;
                        if (peak >= 16.67) table.Rows[index].Cells[2].Style.ForeColor = Warning;
                    }
                }
            }
            if (mods.Count == 0) { table.Dispose(); return null; }
            table.Columns[4].Visible = table.Columns[5].Visible = api;
            int valueWidth = TextRenderer.MeasureText(largest.ToString("N3"), table.Font).Width;
            table.FontChanged += (sender, args) => valueWidth = TextRenderer.MeasureText(largest.ToString("N3"), table.Font).Width;
            table.CellPainting += (sender, args) =>
            {
                if (args.RowIndex < 0 || args.ColumnIndex != 1 || largest <= 0 || !(args.Value is double)) return;
                var cell = args.CellBounds;
                int width = cell.Width - 28 - valueWidth;
                if (width < 12) return;
                args.Paint(args.ClipBounds, args.PaintParts);
                int y = cell.Top + cell.Height / 2 - 2;
                using (var track = new SolidBrush(ControlEdge))
                using (var bar = new SolidBrush(Accent)) {
                    args.Graphics.FillRectangle(track, cell.Left + 9, y, width, 4);
                    args.Graphics.FillRectangle(bar, cell.Left + 9, y, (int)Math.Round(width * (double)args.Value / largest), 4);
                }
                args.Handled = true;
            };
            table.Sort(table.Columns[1], ListSortDirection.Descending);

            var panel = new Panel { Dock = DockStyle.Fill };
            var stats = new TableLayoutPanel {
                Dock = DockStyle.Top, BackColor = Panel, Height = 74, ColumnCount = 5, RowCount = 2,
                Padding = new Padding(12, 8, 12, 6)
            };
            stats.RowStyles.Add(new RowStyle(SizeType.Absolute, 22));
            string[] labels = { "Gameplay FPS", "Native play", "Bridge total", "Lua events", "Lua UI" };
            for (int i = 0; i < labels.Length; ++i)
            {
                stats.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 20));
                stats.Controls.Add(new Label { Text = labels[i], ForeColor = Muted, Dock = DockStyle.Fill }, i, 0);
                stats.Controls.Add(new Label {
                    Text = i == 0 ? session.Groups[2].Value : mean.Groups[i].Value + " ms",
                    Font = new Font("Segoe UI", 14, FontStyle.Bold), ForeColor = i == 0 ? Accent : Paper,
                    Dock = DockStyle.Fill, AutoEllipsis = true
                }, i, 1);
            }
            var context = new Label {
                Dock = DockStyle.Top, Height = 42, TextAlign = ContentAlignment.MiddleLeft, AutoEllipsis = true,
                Text = BridgeText.F("{0} frames     /     {1} over 16.67 ms     /     {2} missed timings          Sort by Peak ms to find spikes.",
                    session.Groups[1].Value, session.Groups[3].Value, session.Groups[4].Value)
            };
            panel.Controls.Add(table);
            panel.Controls.Add(context);
            panel.Controls.Add(stats);
            return panel;
        }

        private static void AddMetric(DataGridView table, string label, int width, string tooltip, bool integer)
        {
            var column = new DataGridViewTextBoxColumn {
                HeaderText = label, Width = width, ValueType = integer ? typeof(long) : typeof(double), ToolTipText = tooltip
            };
            column.DefaultCellStyle.Format = integer ? "N0" : "N3";
            column.HeaderCell.Style.Alignment = DataGridViewContentAlignment.MiddleRight;
            column.DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleRight;
            column.DefaultCellStyle.Padding = new Padding(0, 0, 14, 0);
            table.Columns.Add(column);
        }
    }
}
