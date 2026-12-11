using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;

namespace PzreWorkshopBridge
{
    internal static class ItemIcons
    {
        private const int CellSize = 32;
        private const int Columns = 64;
        private const int MaxHeight = 16384;

        internal static string AddLooseIcons(string output, string key, string registry, string atlas,
            Dictionary<string, string> artwork, out string detail)
        {
            detail = null;
            if (artwork.Count == 0)
                return key;
            string overlay = key + "-loose-1";
            string destination = Path.Combine(output, overlay);
            if (BakeCache.Complete(destination, registry, atlas))
                return overlay;
            string temporary = Path.Combine(output, ".icons-" + Guid.NewGuid().ToString("N"));
            bool created = false;
            try
            {
                string[] rows = File.ReadAllLines(Path.Combine(output, key, registry));
                var candidates = new Dictionary<int, string>();
                for (int index = 0; index < rows.Length; ++index)
                {
                    var fields = rows[index].Split(new[] { '\t' }, 6);
                    string asset;
                    if (fields.Length == 6 && fields[4] == "0" && artwork.TryGetValue(fields[0], out asset))
                        candidates.Add(index, asset);
                }
                var sources = candidates.Values.Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
                if (sources.Length == 0)
                    return key;
                using (var original = new Bitmap(Path.Combine(output, key, atlas)))
                {
                    if (original.Width != CellSize * Columns || original.Height % CellSize != 0 || original.Height >= MaxHeight)
                        return key;
                    int first = original.Height / CellSize * Columns;
                    int count = Math.Min(sources.Length, (MaxHeight - original.Height) / CellSize * Columns);
                    var icons = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
                    using (var image = new Bitmap(original.Width,
                        original.Height + (count + Columns - 1) / Columns * CellSize, PixelFormat.Format32bppArgb))
                    {
                        using (var graphics = Graphics.FromImage(image))
                        {
                            graphics.CompositingMode = CompositingMode.SourceCopy;
                            graphics.DrawImageUnscaled(original, 0, 0);
                            graphics.InterpolationMode = InterpolationMode.HighQualityBicubic;
                            foreach (var source in sources.Take(count))
                            {
                                int index = first + icons.Count;
                                int x = index % Columns * CellSize;
                                int y = index / Columns * CellSize;
                                if (DrawIcon(graphics, source, x, y))
                                    icons.Add(source, index);
                            }
                        }
                        if (icons.Count == 0)
                            return key;
                        foreach (var candidate in candidates)
                        {
                            int icon;
                            if (!icons.TryGetValue(candidate.Value, out icon))
                                continue;
                            var fields = rows[candidate.Key].Split(new[] { '\t' }, 6);
                            fields[4] = icon.ToString(CultureInfo.InvariantCulture);
                            rows[candidate.Key] = string.Join("\t", fields);
                        }
                        Directory.CreateDirectory(temporary);
                        created = true;
                        string texture = Path.Combine(temporary, atlas);
                        string table = Path.Combine(temporary, registry);
                        Directory.CreateDirectory(Path.GetDirectoryName(texture));
                        Directory.CreateDirectory(Path.GetDirectoryName(table));
                        image.Save(texture, ImageFormat.Png);
                        File.WriteAllLines(table, rows, new UTF8Encoding(false));
                    }
                    BakeCache.Publish(temporary, destination, registry, atlas);
                    detail = " Packed " + icons.Count + " original loose item icons.";
                    return overlay;
                }
            }
            catch (Exception error)
            {
                if (!(error is IOException || error is UnauthorizedAccessException ||
                    error is ArgumentException || error is System.Runtime.InteropServices.ExternalException ||
                    error is OutOfMemoryException))
                    throw;
                detail = " Loose item icons could not be packed. " + error.Message;
                return key;
            }
            finally
            {
                if (created && Directory.Exists(temporary))
                {
                    try { Directory.Delete(temporary, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        private static bool DrawIcon(Graphics graphics, string source, int x, int y)
        {
            try
            {
                using (var icon = new Bitmap(source))
                {
                    if (icon.Width > 4096 || icon.Height > 4096)
                        return false;
                    if (icon.Width == CellSize && icon.Height == CellSize)
                        graphics.DrawImageUnscaled(icon, x, y);
                    else
                    {
                        double scale = Math.Min((double)CellSize / icon.Width, (double)CellSize / icon.Height);
                        int width = Math.Max(1, (int)Math.Round(icon.Width * scale));
                        int height = Math.Max(1, (int)Math.Round(icon.Height * scale));
                        var bounds = new Rectangle(x + (CellSize - width) / 2, y + (CellSize - height) / 2, width, height);
                        graphics.DrawImage(icon, bounds, 0, 0, icon.Width, icon.Height, GraphicsUnit.Pixel);
                    }
                }
                return true;
            }
            catch (ArgumentException) { return false; }
            catch (OutOfMemoryException) { return false; }
        }
    }
}
