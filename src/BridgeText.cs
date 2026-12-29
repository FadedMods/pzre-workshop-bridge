using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace PzreWorkshopBridge
{
    // The launcher's own interface text. The English text in the code is the key, so anything missing
    // from assets\bridge-ui.tsv simply stays in English. Logs and reports are always written in English.
    internal static class BridgeText
    {
        private sealed class Original
        {
            internal string Text, Shown, Tip, Accessible;
            internal int Width;
        }

        private static readonly Dictionary<string, Dictionary<string, string>> Languages = Load();
        private static readonly ConditionalWeakTable<object, Original> Originals = new ConditionalWeakTable<object, Original>();
        private static Dictionary<string, string> current;

        internal static void Use(string code)
        {
            Languages.TryGetValue(code, out current);
        }

        internal static string T(string english)
        {
            string value;
            return english != null && current != null && current.TryGetValue(english, out value) ? value : english;
        }

        internal static string F(string english, params object[] values)
        {
            return string.Format(T(english), values);
        }

        // A mod's detail line is written by the scanner in English, with its script count in front.
        internal static string Detail(string english)
        {
            var count = Regex.Match(english ?? "", @"^(\d+) startup script\(s\)\.$");
            return count.Success ? F("{0} startup script(s).", count.Groups[1].Value) : T(english);
        }

        // Bake progress arrives as finished English lines: "Baking Map [2/5: Worldgen & trees]...".
        internal static string Progress(string message)
        {
            if (current == null || message == null) return message;
            var map = Regex.Match(message, @"^(Baking )?[Mm]ap \[(\d+/\d+): ([^\]]+)\](.*)$", RegexOptions.Singleline);
            if (!map.Success) return T(message);
            string rest = map.Groups[4].Value;
            foreach (string part in new[] { "already baked, skipping", "done", "cells", "left" })
                rest = Regex.Replace(rest, @"\b" + part + @"\b", T(part).Replace("$", "$$"));
            return F(map.Groups[1].Success ? "Baking map [{0}: {1}]" : "Map [{0}: {1}]",
                map.Groups[2].Value, T(map.Groups[3].Value)) + rest;
        }

        // Translates every fixed label, button, tooltip and column heading below a control. It can run again
        // after another language is chosen: the English originals are remembered, and text that the
        // program has changed since (counts, status lines) is left for its owner to rebuild.
        internal static void Apply(Control root, ToolTip tips = null)
        {
            root.SuspendLayout();
            try
            {
                bool typed = root is TextBoxBase || root is ComboBox || root is ListBox;
                Original original;
                if (!Originals.TryGetValue(root, out original))
                {
                    original = new Original {
                        Text = typed ? null : root.Text, Shown = typed ? null : root.Text,
                        Tip = tips == null ? null : tips.GetToolTip(root),
                        Accessible = root.AccessibleName, Width = root.Width
                    };
                    Originals.Add(root, original);
                }
                if (!string.IsNullOrEmpty(original.Text) && root.Text == original.Shown)
                    root.Text = original.Shown = T(original.Text);
                if (!string.IsNullOrEmpty(original.Tip)) tips.SetToolTip(root, T(original.Tip));
                if (!string.IsNullOrEmpty(original.Accessible)) root.AccessibleName = T(original.Accessible);
                FitButton(root, original.Width);
                var grid = root as DataGridView;
                if (grid != null)
                    foreach (DataGridViewColumn column in grid.Columns) ApplyColumn(column);
                foreach (Control child in root.Controls) Apply(child, tips);
            }
            finally { root.ResumeLayout(true); }
        }

        private static void ApplyColumn(DataGridViewColumn column)
        {
            Original original;
            if (!Originals.TryGetValue(column, out original))
            {
                original = new Original { Text = column.HeaderText, Tip = column.ToolTipText, Width = column.Width };
                Originals.Add(column, original);
            }
            column.HeaderText = T(original.Text);
            column.ToolTipText = T(original.Tip);
            if (column.InheritedAutoSizeMode == DataGridViewAutoSizeColumnMode.None && column.DataGridView != null)
                column.Width = Math.Max(original.Width, current == null ? 0 : TextRenderer.MeasureText(column.HeaderText,
                    column.DataGridView.ColumnHeadersDefaultCellStyle.Font ?? column.DataGridView.Font).Width + 30);
        }

        // Longer translations widen a button; it never gets narrower than its designed width.
        private static void FitButton(Control control, int designed)
        {
            var button = control as Button;
            if (button == null || button.AutoSize || button.Dock == DockStyle.Fill) return;
            button.Width = current == null ? designed :
                Math.Max(designed, TextRenderer.MeasureText(button.Text, button.Font).Width + 22);
        }

        // For a button whose text the program changes itself.
        internal static void Fit(Button button)
        {
            Original original;
            if (Originals.TryGetValue(button, out original)) FitButton(button, original.Width);
        }

        private static Dictionary<string, Dictionary<string, string>> Load()
        {
            var result = new Dictionary<string, Dictionary<string, string>>(StringComparer.Ordinal);
            using (var stream = typeof(BridgeText).Assembly.GetManifestResourceStream("Pzre.BridgeUi"))
            {
                if (stream == null) return result;
                using (var reader = new StreamReader(stream, Encoding.UTF8))
                {
                    string[] codes = reader.ReadLine().Split('\t');
                    for (int i = 1; i < codes.Length; i++)
                        result[codes[i]] = new Dictionary<string, string>(StringComparer.Ordinal);
                    string line;
                    while ((line = reader.ReadLine()) != null)
                    {
                        string[] cells = line.Split('\t');
                        for (int i = 1; i < cells.Length && i < codes.Length; i++)
                            if (cells[i].Length > 0) result[codes[i]][cells[0]] = cells[i];
                    }
                }
            }
            return result;
        }
    }
}
