using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;

namespace PzreWorkshopBridge
{
    internal static class TownTileProperties
    {
        private static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        private static readonly CultureInfo Culture = CultureInfo.InvariantCulture;
        private const string ReservedSprite = "__pzre_reserved_tile_";

        internal static void WriteSprite(BinaryWriter output, string name, Dictionary<string, string> values,
            Dictionary<string, int> ids)
        {
            bool floor = Has(values, "solidfloor");
            bool wallNorth = Has(values, "WallN", "WallNTrans", "WallNW", "WallNWTrans");
            bool wallWest = Has(values, "WallW", "WallWTrans", "WallNW", "WallNWTrans");
            bool windowNorth = Has(values, "windowN");
            bool windowWest = Has(values, "windowW");
            bool doorNorth = Has(values, "doorN");
            bool doorWest = Has(values, "doorW");
            bool window = windowNorth || windowWest;
            bool door = doorNorth || doorWest;
            bool north = wallNorth || Has(values, "HoppableN", "TallHoppableN", "cutN");
            bool west = wallWest || Has(values, "HoppableW", "TallHoppableW", "cutW");
            ushort render = (ushort)(Bit(floor, 1) | Bit(!window && (north || doorNorth), 2) |
                Bit(!window && (west || doorWest), 4) | Bit(!window && !door && (wallNorth || wallWest), 0x8000));
            if (door)
                render = (ushort)(Bit(doorNorth, 0x20) | Bit(doorWest, 0x40));
            long afterRegion = output.BaseStream.Position;
            output.BaseStream.Seek(-6, SeekOrigin.Current);
            output.Write(render);
            output.BaseStream.Position = afterRegion;

            ushort alternative = RelativeId(values, "OpenTileOffset", name, ids);
            if (alternative == ushort.MaxValue)
                alternative = RelativeId(values, "ClosedTileOffset", name, ids);
            byte variant = 0;
            if (window)
            {
                if (alternative != ushort.MaxValue)
                    variant = 7;
                else if (Has(values, "WindowLocked", "WindowShape"))
                    variant = 4;
            }
            else if (door && alternative != ushort.MaxValue)
                variant = doorNorth ? (byte)1 : (byte)2;

            output.Write((byte)(Bit(floor, 1) | Bit(windowNorth || doorNorth, 2) | Bit(windowWest || doorWest, 4)));
            output.Write((byte)(windowNorth ? 1 : windowWest ? 2 : 0));
            output.Write((byte)(door ? 4 : 0));
            output.Write(new byte[7]);
            output.Write((byte)1);
            output.Write((byte)1);
            output.Write(alternative);
            output.Write(variant);
            output.Write((byte)(Bit(!window && !door && wallNorth, 8) | Bit(!window && !door && wallWest, 16) |
                Bit(!floor && !window && !door && !wallNorth && !wallWest, 32)));
        }

        internal static Dictionary<string, List<byte[]>> Extend(TownPack catalog, List<string> assigned,
            Dictionary<string, Dictionary<string, string>> definitions, Dictionary<string, int> ids, Dictionary<string, int> drawable)
        {
            var result = new Dictionary<string, List<byte[]>>();
            var names = new StringBuilder();
            var craft = new StringBuilder();
            var footsteps = new StringBuilder();
            var stepTypes = new HashSet<string>(Utf8.GetString(catalog.Read("footsteps")).Split('\n')
                .Select(line => line.Trim().Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries))
                .Where(columns => columns.Length == 2).Select(columns => columns[1]), StringComparer.Ordinal);
            using (var collide = new MemoryStream(assigned.Count * 4))
            using (var smashed = new MemoryStream(assigned.Count * 2))
            using (var masks = new BinaryWriter(collide, Utf8, true))
            using (var glass = new BinaryWriter(smashed, Utf8, true))
            {
                var empty = new Dictionary<string, string>(StringComparer.Ordinal);
                foreach (string name in assigned)
                {
                    string id = ids[name].ToString(Culture);
                    bool present = drawable.ContainsKey(name);
                    names.Append(present ? name : ReservedSprite + id).Append('\n');
                    Dictionary<string, string> values;
                    if (!present || !definitions.TryGetValue(name, out values))
                        values = empty;
                    masks.Write(Collision(name, values));
                    glass.Write(RelativeId(values, "SmashedTileOffset", name, drawable));
                    if (Has(values, "GenericCraftingSurface"))
                        craft.Append(id).Append('\n');
                    string step = Value(values, "FootstepMaterial");
                    if (stepTypes.Contains(step))
                        footsteps.Append(id).Append(' ').Append(step).Append('\n');
                }
                masks.Flush();
                glass.Flush();
                // A custom bake may omit the final newline. Keep its last ID separate from our first.
                AppendTable(result, catalog, "names", names);
                result.Add("collide", new List<byte[]> { collide.ToArray() });
                result.Add("smashed", new List<byte[]> { smashed.ToArray() });
            }
            AppendTable(result, catalog, "craft_surfaces", craft);
            AppendTable(result, catalog, "footsteps", footsteps);
            return result;
        }

        private static void AppendTable(Dictionary<string, List<byte[]>> sections, TownPack catalog, string name,
            StringBuilder rows)
        {
            if (rows.Length == 0)
                return;
            byte[] existing = catalog.Read(name);
            if (existing.Length != 0 && existing[existing.Length - 1] != '\n')
                rows.Insert(0, '\n');
            sections.Add(name, new List<byte[]> { Utf8.GetBytes(rows.ToString()) });
        }

        internal static void WriteOverlay(string path, Dictionary<string, Dictionary<string, string>> definitions,
            Dictionary<string, int> names)
        {
            using (var output = new StreamWriter(path, false, Utf8))
            {
                output.NewLine = "\n";
                output.WriteLine("pzre-workshop-tiles\t1");
                foreach (var sprite in definitions.Where(entry => names.ContainsKey(entry.Key))
                    .OrderBy(entry => entry.Key, StringComparer.Ordinal))
                {
                    foreach (var property in sprite.Value.OrderBy(entry => entry.Key, StringComparer.Ordinal))
                    {
                        if (property.Key.IndexOfAny(new[] { '\0', '\r', '\n', '\t' }) >= 0 ||
                            property.Value.IndexOfAny(new[] { '\0', '\r', '\n', '\t' }) >= 0)
                            continue;
                        output.Write(sprite.Key);
                        output.Write('\t');
                        output.Write(property.Key);
                        output.Write('\t');
                        output.WriteLine(property.Value);
                    }
                }
            }
        }

        private static ushort RelativeId(Dictionary<string, string> values, string property, string name,
            Dictionary<string, int> ids)
        {
            int offset, number, id;
            int split = name.LastIndexOf('_');
            if (split < 0 || !int.TryParse(Value(values, property), NumberStyles.Integer, Culture, out offset) ||
                !int.TryParse(name.Substring(split + 1), NumberStyles.None, Culture, out number) || offset == 0)
                return ushort.MaxValue;
            string alternative = name.Substring(0, split + 1) + ((long)number + offset).ToString(Culture);
            return ids.TryGetValue(alternative, out id) && id < ushort.MaxValue ? (ushort)id : ushort.MaxValue;
        }

        private static uint Collision(string name, Dictionary<string, string> p)
        {
            // These are the town baker's v6 collision and line-of-sight bits.
            bool garage = Has(p, "GarageDoor");
            bool tree = Has(p, "tree");
            bool northWall = Has(p, "WallN", "WallNW");
            bool westWall = Has(p, "WallW", "WallNW");
            uint mask = Bit(!garage && Has(p, "collideN", "WallN", "WallNTrans", "WallNW", "WallNWTrans",
                "WindowN", "UnbreakableWindowN", "UnbreakableWindowNW", "HoppableN"), 1);
            mask |= Bit(!garage && Has(p, "collideW", "WallW", "WallWTrans", "WallNW", "WallNWTrans",
                "WindowW", "UnbreakableWindowW", "UnbreakableWindowNW", "HoppableW"), 2);
            mask |= Bit(!tree && Has(p, "solid"), 4) | Bit(Has(p, "solidtrans"), 8) |
                Bit(Has(p, "HoppableN") && !Has(p, "WindowN"), 0x10) | Bit(Has(p, "HoppableW") && !Has(p, "WindowW"), 0x20) |
                Bit(Has(p, "TallHoppableN") && !Has(p, "WallNTrans"), 0x40) |
                Bit(Has(p, "TallHoppableW") && !Has(p, "WallWTrans"), 0x80) |
                Bit(Has(p, "WindowN"), 0x100) | Bit(Has(p, "WindowW"), 0x200) |
                Bit(Has(p, "windowN"), 0x400) | Bit(Has(p, "windowW"), 0x800) |
                Bit(Has(p, "CantClimb"), 0x1000) | Bit(Has(p, "solidfloor"), 0x2000) | Bit(tree, 0x4000) |
                Bit(name.StartsWith("f_bushes_1_", StringComparison.Ordinal) || Has(p, "Bush"), 0x8000) |
                Bit(tree && Number(p, "tree") > 2, 0x10000);
            string movement = Value(p, "Movement");
            mask |= Bit(movement == "hedgelow" || movement == "hedgehigh", 0x20000) |
                Bit(Has(p, "wall", "WallN", "WallNTrans", "WallW", "WallWTrans", "WallNW", "WallNWTrans",
                    "UnbreakableWindowN", "UnbreakableWindowW", "UnbreakableWindowNW"), 0x40000) |
                Bit(Has(p, "CloseSneakBonus"), 0x80000) | Bit(Number(p, "CloseSneakBonus") > 100, 0x100000) |
                Bit(Has(p, "WindowLocked"), 0x200000) | Bit(Has(p, "WestRoofB", "WestRoofM", "WestRoofT"), 0x400000) |
                Bit(Has(p, "isEave"), 0x800000) | Bit(Has(p, "doorN"), 0x1000000) | Bit(Has(p, "doorW"), 0x2000000) |
                Bit(Has(p, "water"), 0x4000000) | Bit(northWall, 0x20000000) | Bit(westWall, 0x40000000) |
                Bit(!tree && Has(p, "StopCar"), 0x80000000);
            if (!Has(p, "WallSE"))
            {
                mask |= Bit(Has(p, "windowN") || (!Has(p, "HoppableN", "TallHoppableN") &&
                    Has(p, "cutN", "WallN", "WallNTrans", "WallNW", "WallNWTrans", "WindowN", "DoorWallN",
                        "DoorWallNTrans", "UnbreakableWindowN", "UnbreakableWindowNW")), 0x8000000);
                mask |= Bit(Has(p, "windowW") || (!Has(p, "HoppableW", "TallHoppableW") &&
                    Has(p, "cutW", "WallW", "WallWTrans", "WallNW", "WallNWTrans", "WindowW", "DoorWallW",
                        "DoorWallWTrans", "UnbreakableWindowW", "UnbreakableWindowNW")), 0x10000000);
            }
            return mask;
        }

        private static uint Bit(bool set, uint mask)
        {
            return set ? mask : 0;
        }

        private static bool Has(Dictionary<string, string> values, params string[] names)
        {
            return names.Any(values.ContainsKey);
        }

        private static int Number(Dictionary<string, string> values, string name)
        {
            int number;
            return int.TryParse(Value(values, name), NumberStyles.Integer, Culture, out number) ? number : 0;
        }

        private static string Value(Dictionary<string, string> values, string name)
        {
            string value;
            return values.TryGetValue(name, out value) ? value : "";
        }
    }
}
