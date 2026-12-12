using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;

namespace PzreWorkshopBridge
{
    // The one translation step every mod model takes before the fork's baker reads it, whichever bake stages it.
    // Build 42 looks for a model as name.fbx, then .glb, then .x (FileTask_AbstractLoadModel) and imports each one
    // through Assimp with the same steps (MakeLeftHanded, Triangulate, LimitBoneWeights). pzrbak reads only text .X
    // without comments, and one file it cannot read fails the whole bake. So:
    //   binary .X  the same tokens as text (XBinary)
    //   text .X    its // and # comments removed (Blender's exporter writes them)
    //   FBX        the text .X that Assimp imports to the same mesh. Assimp's X importer mirrors z, flips the
    //              winding and reads v as 1 - v; the game's MakeLeftHanded mirrors z again. So an FBX vertex is
    //              written with z mirrored, v flipped and each face reversed, and each cluster's stored Transform
    //              (mesh space to bone space, what Assimp 5 keeps as the bone offset) mirrored the same way.
    // Every result is checked with pzrbak's own reading rules; one it would still refuse is reported, not staged.
    internal static class ModelTranslate
    {
        private static readonly Encoding Latin1 = Encoding.GetEncoding(28591);

        internal static bool IsFbx(byte[] data)
        {
            if (FbxReader.IsBinary(data)) return true;
            string head = Latin1.GetString(data, 0, Math.Min(data.Length, 512));
            return head.Contains("FBXHeaderExtension") || head.StartsWith("; FBX", StringComparison.Ordinal);
        }

        // A .X file as pzrbak reads it, or null with the reason it would still be refused.
        internal static byte[] XForFork(byte[] data, out string problem)
        {
            byte[] text;
            try
            {
                text = XBinary.IsBinary(data) ? XBinary.ToText(data) : StripComments(data);
            }
            catch (InvalidDataException error)
            {
                problem = error.Message;
                return null;
            }
            problem = CheckX(text);
            return problem == null ? text : null;
        }

        // An FBX model as text .X, or null with the reason. With a skeleton (the stock body .X), the model replaces
        // that body: the stock skeleton frames are kept as they are, since the fork builds the player's skeleton
        // from them, and skin weights on bones that skeleton lacks are left out.
        internal static byte[] FbxToX(byte[] data, byte[] skeleton, out string problem)
        {
            try
            {
                var parts = FbxMeshes(FbxReader.Read(data));
                if (parts.Count == 0)
                    throw new InvalidDataException("The FBX file has no mesh.");
                string prefix = null;
                HashSet<string> bones = null;
                if (skeleton != null)
                {
                    prefix = SkeletonPrefix(Latin1.GetString(StripComments(skeleton)), out bones);
                    double kept = 0, total = 0;
                    foreach (var part in parts)
                        foreach (var skin in part.Skins)
                        {
                            double sum = skin.Weights.Sum();
                            total += sum;
                            if (bones.Contains(skin.Bone)) kept += sum;
                        }
                    if (parts.Any(part => part.Skins.Count == 0) || total <= 0 || kept < total * 0.95)
                        throw new InvalidDataException("The FBX body is not skinned to the stock skeleton.");
                    foreach (var part in parts)
                        part.Skins.RemoveAll(skin => !bones.Contains(skin.Bone));
                }
                byte[] text = Latin1.GetBytes(WriteX(parts, prefix));
                problem = CheckX(text);
                return problem == null ? text : null;
            }
            catch (InvalidDataException error)
            {
                problem = error.Message;
                return null;
            }
            catch (ArgumentException error)
            {
                problem = "Malformed FBX data: " + error.Message;
                return null;
            }
            catch (OverflowException)
            {
                problem = "An FBX count is out of range.";
                return null;
            }
        }

        // Comments run from // or # to the end of the line, outside quoted strings.
        internal static byte[] StripComments(byte[] data)
        {
            int first = -1;
            bool quoted = false;
            for (int i = 0; i < data.Length && first < 0; ++i)
            {
                if (data[i] == '"') quoted = !quoted;
                else if (!quoted && (data[i] == '#' || (data[i] == '/' && i + 1 < data.Length && data[i + 1] == '/')))
                    first = i;
                else if (data[i] == '\n') quoted = false;
            }
            if (first < 0) return data;
            var output = new MemoryStream(data.Length);
            output.Write(data, 0, first);
            quoted = false;
            for (int i = first; i < data.Length; ++i)
            {
                byte c = data[i];
                if (!quoted && (c == '#' || (c == '/' && i + 1 < data.Length && data[i + 1] == '/')))
                {
                    while (i < data.Length && data[i] != '\n') ++i;
                    if (i < data.Length) output.WriteByte((byte)'\n');
                    quoted = false;
                    continue;
                }
                if (c == '"') quoted = !quoted;
                else if (c == '\n') quoted = false;
                output.WriteByte(c);
            }
            return output.ToArray();
        }

        // ---- pzrbak's reading rules (pzrbak_x.odin x_tokens and x_mesh), and what would crash it ----

        internal static string CheckX(byte[] data)
        {
            var toks = XTokens(Latin1.GetString(data));
            int n = toks.Count, i = 0;
            Func<int, string> at = k =>
            {
                if (k >= n) throw new XReject("ends early");
                return toks[k];
            };
            Func<string, double> num = t =>
            {
                double value;
                if (!double.TryParse(t, NumberStyles.Float, CultureInfo.InvariantCulture, out value))
                    throw new XReject("\"" + t + "\" is no number");
                return value;
            };
            Func<string, int> count = t =>
            {
                int value;
                if (!int.TryParse(t, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out value) || value < 0)
                    throw new XReject("\"" + t + "\" is no count");
                return value;
            };
            try
            {
                while (i < n)
                {
                    string t = toks[i];
                    if (t == "template") { i = SkipBlock(toks, i + 2); continue; }
                    if (t == "Frame") { ++i; if (at(i) != "{") ++i; ++i; continue; }
                    if (t == "FrameTransformMatrix") { i += 2; for (int k = 0; k < 16; ++k) num(at(i + k)); i += 17; continue; }
                    if (t != "Mesh") { ++i; continue; }
                    ++i;
                    if (at(i) != "{") ++i;
                    ++i;
                    int nv = count(at(i++));
                    for (int v = 0; v < nv; ++v) { num(at(i)); num(at(i + 1)); num(at(i + 2)); i += 3; }
                    int nf = count(at(i++));
                    var arity = new int[nf];
                    for (int f = 0; f < nf; ++f)
                    {
                        int k = count(at(i++));
                        if (k < 3) throw new XReject("a face has " + k + " corners");
                        arity[f] = k;
                        for (int j = 0; j < k; ++j)
                            if (count(at(i + j)) >= nv) throw new XReject("a face corner is out of range");
                        i += k;
                    }
                    while (at(i) != "}")
                    {
                        string w = toks[i];
                        if (w == "MeshNormals")
                        {
                            ++i; if (at(i) != "{") ++i; ++i;
                            int nn = count(at(i++));
                            for (int v = 0; v < nn; ++v) { num(at(i)); num(at(i + 1)); num(at(i + 2)); i += 3; }
                            int nfn = count(at(i++));
                            for (int f = 0; f < nfn; ++f)
                            {
                                int k = count(at(i++));
                                for (int j = 0; j < k; ++j)
                                    if (count(at(i + j)) >= nn && f < nf && j < arity[f])
                                        throw new XReject("a normal index is out of range");
                                i += k;
                            }
                            ++i;
                        }
                        else if (w == "MeshTextureCoords")
                        {
                            ++i; if (at(i) != "{") ++i; ++i;
                            int nu = count(at(i++));
                            for (int v = 0; v < nu; ++v) { num(at(i)); num(at(i + 1)); i += 2; }
                            ++i;
                        }
                        else if (w == "SkinWeights")
                        {
                            i += 3;
                            int k = count(at(i++));
                            for (int j = 0; j < k; ++j)
                                if (count(at(i + j)) >= nv) throw new XReject("a skin vertex is out of range");
                            i += k;
                            for (int j = 0; j < k; ++j) num(at(i + j));
                            i += k;
                            for (int j = 0; j < 16; ++j) num(at(i + j));
                            i += 17;
                        }
                        else if (w == "{") i = SkipBlock(toks, i);
                        else if (i + 1 < n && toks[i + 1] == "{") i = SkipBlock(toks, i + 1);
                        else if (i + 2 < n && toks[i + 2] == "{") i = SkipBlock(toks, i + 2);
                        else ++i;
                    }
                    ++i;
                }
            }
            catch (XReject reject)
            {
                return reject.Message;
            }
            return null;
        }

        private sealed class XReject : Exception
        {
            internal XReject(string message) : base(message) { }
        }

        private static int SkipBlock(List<string> toks, int i)
        {
            int depth = 0, j = i;
            while (j < toks.Count)
            {
                string t = toks[j++];
                if (t == "{") ++depth;
                else if (t == "}" && --depth == 0) return j;
            }
            return j;
        }

        private static List<string> XTokens(string text)
        {
            var output = new List<string>(text.Length / 4);
            int i = 0, n = text.Length;
            Func<char, bool> digit = c => c >= '0' && c <= '9';
            Func<char, bool> alpha = c => (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
            Func<int, int> exponent = k =>
            {
                if (k < n && (text[k] == 'e' || text[k] == 'E'))
                {
                    int j = k + 1;
                    if (j < n && (text[j] == '+' || text[j] == '-')) ++j;
                    int e = j;
                    while (e < n && digit(text[e])) ++e;
                    if (e > j) return e;
                }
                return k;
            };
            while (i < n)
            {
                char c = text[i];
                if (c == '"')
                {
                    int e = text.IndexOf('"', i + 1);
                    if (e >= 0) { output.Add(text.Substring(i, e - i + 1)); i = e + 1; continue; }
                }
                if (c == '{' || c == '}') { output.Add(c.ToString()); ++i; continue; }
                int s = i;
                if (s < n && (text[s] == '+' || text[s] == '-')) ++s;
                int d = s;
                while (d < n && digit(text[d])) ++d;
                if (d < n && text[d] == '.' && d + 1 < n && digit(text[d + 1]))
                {
                    int f = d + 1;
                    while (f < n && digit(text[f])) ++f;
                    int e = exponent(f);
                    output.Add(text.Substring(i, e - i));
                    i = e;
                    continue;
                }
                if (d > s)
                {
                    int e = exponent(d);
                    output.Add(text.Substring(i, e - i));
                    i = e;
                    continue;
                }
                if (alpha(c))
                {
                    int e = i + 1;
                    while (e < n && (alpha(text[e]) || digit(text[e]) || text[e] == '-' || text[e] == '.')) ++e;
                    output.Add(text.Substring(i, e - i));
                    i = e;
                    continue;
                }
                ++i;
            }
            return output;
        }

        // ---- FBX meshes ----

        private sealed class Skin
        {
            internal string Bone;
            internal List<int> Vertices = new List<int>();
            internal List<double> Weights = new List<double>();
            internal double[] Offset; // file order, already mirrored
        }

        private sealed class Part
        {
            internal List<double[]> Positions = new List<double[]>();
            internal List<double[]> Normals = new List<double[]>();
            internal List<double[]> Uvs = new List<double[]>();
            internal List<int[]> Faces = new List<int[]>();
            internal List<Skin> Skins = new List<Skin>();
        }

        private struct Corner : IEquatable<Corner>
        {
            internal int Point;
            internal double Nx, Ny, Nz, U, V;

            public bool Equals(Corner other)
            {
                return Point == other.Point && Nx == other.Nx && Ny == other.Ny && Nz == other.Nz && U == other.U && V == other.V;
            }

            public override bool Equals(object obj) { return obj is Corner && Equals((Corner)obj); }

            public override int GetHashCode()
            {
                unchecked
                {
                    int hash = Point * 397;
                    hash = hash * 31 + Nx.GetHashCode();
                    hash = hash * 31 + Ny.GetHashCode();
                    hash = hash * 31 + Nz.GetHashCode();
                    hash = hash * 31 + U.GetHashCode();
                    return hash * 31 + V.GetHashCode();
                }
            }
        }

        private static List<Part> FbxMeshes(FbxNode root)
        {
            FbxNode objects = root.Child("Objects"), connections = root.Child("Connections");
            if (objects == null || connections == null)
                throw new InvalidDataException("The FBX file has no objects or connections.");
            var byId = new Dictionary<long, FbxNode>();
            foreach (var node in objects.Children)
                if (node.Props.Count > 0 && node.Props[0] is long)
                    byId[(long)node.Props[0]] = node;
            var parents = new Dictionary<long, List<long>>();
            var children = new Dictionary<long, List<long>>();
            foreach (var link in connections.All("C"))
            {
                if (link.Props.Count < 3 || !"OO".Equals(link.Props[0]) || !(link.Props[1] is long) || !(link.Props[2] is long))
                    continue;
                long child = (long)link.Props[1], parent = (long)link.Props[2];
                Add(parents, child, parent);
                Add(children, parent, child);
            }
            Func<long, string, string, IEnumerable<FbxNode>> linked = (id, name, kind) =>
            {
                List<long> ids;
                if (!children.TryGetValue(id, out ids)) return new FbxNode[0];
                return ids.Where(byId.ContainsKey).Select(k => byId[k])
                    .Where(node => node.Name == name && (kind == null || (node.Props.Count > 2 && kind.Equals(node.Props[2]))));
            };
            Func<long, FbxNode> modelOf = id =>
            {
                List<long> ids;
                if (!parents.TryGetValue(id, out ids)) return null;
                return ids.Where(byId.ContainsKey).Select(k => byId[k]).FirstOrDefault(node => node.Name == "Model");
            };
            Func<FbxNode, Mat> global = null;
            global = model =>
            {
                Mat local = LocalTransform(model);
                var seen = new HashSet<long> { (long)model.Props[0] };
                FbxNode parent = modelOf((long)model.Props[0]);
                while (parent != null && seen.Add((long)parent.Props[0]))
                {
                    local = LocalTransform(parent) * local;
                    parent = modelOf((long)parent.Props[0]);
                }
                return local;
            };

            var parts = new List<Part>();
            foreach (var geometry in objects.All("Geometry"))
            {
                if (geometry.Props.Count < 3 || !"Mesh".Equals(geometry.Props[2]) || !(geometry.Props[0] is long))
                    continue;
                long id = (long)geometry.Props[0];
                FbxNode model = modelOf(id);
                double[] points = Doubles(geometry.Child("Vertices"));
                long[] polygon = Longs(geometry.Child("PolygonVertexIndex"));
                if (points == null || polygon == null || polygon.Length == 0) continue;
                int pointCount = points.Length / 3;
                Mat geometric = model == null ? Mat.Identity : GeometricTransform(model);

                var clusters = linked(id, "Deformer", "Skin").SelectMany(skin => linked((long)skin.Props[0], "Deformer", "Cluster")).ToList();
                bool skinned = clusters.Count != 0;
                // A skinned mesh stays in its own space (the offsets carry the rest); a static one is placed where
                // its model sits, as the game places it on its bone.
                Mat place = skinned || model == null ? geometric : global(model) * geometric;

                var corners = new int[polygon.Length];
                var polygonOf = new int[polygon.Length];
                int polygons = 0;
                for (int k = 0; k < polygon.Length; ++k)
                {
                    long index = polygon[k];
                    bool last = index < 0;
                    if (last) index = ~index;
                    if (index >= pointCount) throw new InvalidDataException("An FBX polygon names a missing vertex.");
                    corners[k] = (int)index;
                    polygonOf[k] = polygons;
                    if (last) ++polygons;
                }
                double[][] normals = Layer(geometry.Child("LayerElementNormal"), "Normals", "NormalsIndex", 3, corners, polygonOf);
                double[][] uvs = Layer(geometry.All("LayerElementUV").FirstOrDefault(), "UV", "UVIndex", 2, corners, polygonOf);

                var part = new Part();
                var index0 = new Dictionary<Corner, int>();
                var vertexOf = new int[corners.Length];
                var byPoint = new List<int>[pointCount];
                Mat normalMatrix = place.Linear();
                for (int k = 0; k < corners.Length; ++k)
                {
                    double[] normal = normals == null ? new double[3] : normals[k];
                    double[] uv = uvs == null ? new double[2] : uvs[k];
                    var corner = new Corner { Point = corners[k], Nx = normal[0], Ny = normal[1], Nz = normal[2], U = uv[0], V = uv[1] };
                    int vertex;
                    if (!index0.TryGetValue(corner, out vertex))
                    {
                        vertex = part.Positions.Count;
                        index0.Add(corner, vertex);
                        int p = corners[k] * 3;
                        double[] position = place.Apply(points[p], points[p + 1], points[p + 2], 1);
                        double[] n = Normalize(normalMatrix.Apply(normal[0], normal[1], normal[2], 0));
                        part.Positions.Add(new[] { position[0], position[1], -position[2] });
                        part.Normals.Add(new[] { n[0], n[1], -n[2] });
                        part.Uvs.Add(new[] { uv[0], 1 - uv[1] });
                        (byPoint[corners[k]] ?? (byPoint[corners[k]] = new List<int>())).Add(vertex);
                    }
                    vertexOf[k] = vertex;
                }
                for (int start = 0; start < corners.Length; )
                {
                    int end = start;
                    while (end < corners.Length && polygonOf[end] == polygonOf[start]) ++end;
                    for (int k = start + 1; k + 1 < end; ++k)
                        part.Faces.Add(new[] { vertexOf[start], vertexOf[k + 1], vertexOf[k] });
                    start = end;
                }

                Mat unplace = skinned ? geometric.Inverse() : Mat.Identity;
                foreach (var cluster in clusters)
                {
                    long[] indexes = Longs(cluster.Child("Indexes"));
                    double[] weights = Doubles(cluster.Child("Weights"));
                    if (indexes == null || weights == null) continue;
                    FbxNode bone = linked((long)cluster.Props[0], "Model", null).FirstOrDefault();
                    if (bone == null) continue;
                    double[] transform = Doubles(cluster.Child("Transform"));
                    Mat offset;
                    if (transform != null && transform.Length == 16)
                        offset = Mat.FromFile(transform);
                    else
                    {
                        double[] link = Doubles(cluster.Child("TransformLink"));
                        if (link == null || link.Length != 16 || model == null) continue;
                        offset = Mat.FromFile(link).Inverse() * global(model);
                    }
                    var skin = new Skin { Bone = ObjectName(bone), Offset = Mirror((offset * unplace).ToFile()) };
                    for (int k = 0; k < Math.Min(indexes.Length, weights.Length); ++k)
                    {
                        if (indexes[k] < 0 || indexes[k] >= pointCount || byPoint[indexes[k]] == null || weights[k] <= 0) continue;
                        foreach (int vertex in byPoint[indexes[k]])
                        {
                            skin.Vertices.Add(vertex);
                            skin.Weights.Add(weights[k]);
                        }
                    }
                    if (skin.Vertices.Count != 0) part.Skins.Add(skin);
                }
                if (part.Faces.Count != 0) parts.Add(part);
            }
            return parts;
        }

        private static void Add(Dictionary<long, List<long>> map, long key, long value)
        {
            List<long> list;
            if (!map.TryGetValue(key, out list)) map.Add(key, list = new List<long>());
            list.Add(value);
        }

        // A layer's value for each polygon corner (pzrbak_fbx.odin fbx_layer).
        private static double[][] Layer(FbxNode element, string values, string index, int width, int[] corners, int[] polygonOf)
        {
            if (element == null) return null;
            double[] data = Doubles(element.Child(values));
            if (data == null) return null;
            long[] indexes = Longs(element.Child(index));
            string mapping = Text(element.Child("MappingInformationType"));
            string reference = Text(element.Child("ReferenceInformationType"));
            bool indexed = indexes != null && (reference == "IndexToDirect" || reference == "Index");
            var output = new double[corners.Length][];
            for (int k = 0; k < corners.Length; ++k)
            {
                long at = mapping == "ByVertice" || mapping == "ByVertex" || mapping == "ByControlPoint" ? corners[k]
                    : mapping == "ByPolygon" ? polygonOf[k] : mapping == "AllSame" ? 0 : k;
                if (indexed) at = at < indexes.Length ? indexes[at] : -1;
                var value = new double[width];
                if (at >= 0 && (at + 1) * width <= data.Length)
                    for (int c = 0; c < width; ++c) value[c] = data[at * width + c];
                output[k] = value;
            }
            return output;
        }

        private static double[] Normalize(double[] v)
        {
            double length = Math.Sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            return length > 1e-12 ? new[] { v[0] / length, v[1] / length, v[2] / length } : new double[3];
        }

        // The mirror S M S with S = diag(1, 1, -1, 1): the entries with exactly one index on z change sign.
        private static double[] Mirror(double[] file)
        {
            var output = (double[])file.Clone();
            for (int k = 0; k < 16; ++k)
                if ((k / 4 == 2) != (k % 4 == 2)) output[k] = -output[k];
            return output;
        }

        internal static string ObjectName(FbxNode node)
        {
            string name = node.Props.Count > 1 ? node.Props[1] as string ?? "" : "";
            int binary = name.IndexOf("\0\u0001", StringComparison.Ordinal);
            if (binary >= 0) return name.Substring(0, binary);
            int ascii = name.IndexOf("::", StringComparison.Ordinal);
            return ascii >= 0 ? name.Substring(ascii + 2) : name;
        }

        private static string Text(FbxNode node)
        {
            return node != null && node.Props.Count > 0 ? node.Props[0] as string ?? "" : "";
        }

        private static double[] Doubles(FbxNode node)
        {
            if (node == null || node.Props.Count == 0) return null;
            var values = node.Props[0] as double[];
            if (values != null) return values;
            var integers = node.Props[0] as long[];
            return integers == null ? null : integers.Select(v => (double)v).ToArray();
        }

        private static long[] Longs(FbxNode node)
        {
            if (node == null || node.Props.Count == 0) return null;
            var values = node.Props[0] as long[];
            if (values != null) return values;
            var reals = node.Props[0] as double[];
            return reals == null ? null : reals.Select(v => (long)v).ToArray();
        }

        private static Dictionary<string, double[]> Properties(FbxNode model)
        {
            var output = new Dictionary<string, double[]>(StringComparer.Ordinal);
            FbxNode block = model.Child("Properties70");
            if (block == null) return output;
            foreach (var p in block.All("P"))
            {
                if (p.Props.Count < 5) continue;
                string name = p.Props[0] as string;
                if (name == null) continue;
                var values = new List<double>();
                for (int k = 4; k < p.Props.Count; ++k)
                {
                    if (p.Props[k] is double) values.Add((double)p.Props[k]);
                    else if (p.Props[k] is long) values.Add((long)p.Props[k]);
                }
                output[name] = values.ToArray();
            }
            return output;
        }

        private static double[] Vector(Dictionary<string, double[]> properties, string name, double fallback)
        {
            double[] value;
            return properties.TryGetValue(name, out value) && value.Length >= 3 ? value : new[] { fallback, fallback, fallback };
        }

        // The model's local transform without pivots: T * Rpre * R * Rpost^-1 * S, Euler XYZ in degrees.
        private static Mat LocalTransform(FbxNode model)
        {
            var p = Properties(model);
            double[] order;
            if (p.TryGetValue("RotationOrder", out order) && order.Length > 0 && order[0] != 0)
                throw new InvalidDataException("An FBX model uses a rotation order other than XYZ.");
            Mat rotation = Mat.Euler(Vector(p, "PreRotation", 0)) * Mat.Euler(Vector(p, "Lcl Rotation", 0)) *
                Mat.Euler(Vector(p, "PostRotation", 0)).Inverse();
            return Mat.Translation(Vector(p, "Lcl Translation", 0)) * rotation * Mat.Scaling(Vector(p, "Lcl Scaling", 1));
        }

        private static Mat GeometricTransform(FbxNode model)
        {
            var p = Properties(model);
            return Mat.Translation(Vector(p, "GeometricTranslation", 0)) * Mat.Euler(Vector(p, "GeometricRotation", 0)) *
                Mat.Scaling(Vector(p, "GeometricScaling", 1));
        }

        // ---- The .X text ----

        // The stock body's text before the frame holding its mesh: templates, skeleton and bind data.
        private static string SkeletonPrefix(string body, out HashSet<string> bones)
        {
            int mesh = -1;
            foreach (System.Text.RegularExpressions.Match match in
                System.Text.RegularExpressions.Regex.Matches(body, @"(?m)^[ \t]*Mesh\b"))
            {
                mesh = match.Index;
                break;
            }
            if (mesh < 0) throw new InvalidDataException("The stock body has no mesh.");
            int frame = body.LastIndexOf("\nFrame ", mesh, StringComparison.Ordinal);
            if (frame < 0) throw new InvalidDataException("The stock body's mesh is not in a top-level frame.");
            string prefix = body.Substring(0, frame + 1);
            bones = new HashSet<string>(StringComparer.Ordinal);
            foreach (System.Text.RegularExpressions.Match match in
                System.Text.RegularExpressions.Regex.Matches(prefix, @"\bFrame\s+([A-Za-z_][A-Za-z0-9_.-]*)\s*\{"))
                bones.Add(match.Groups[1].Value);
            return prefix;
        }

        private static string WriteX(List<Part> parts, string skeleton)
        {
            var text = new StringBuilder(1 << 16);
            if (skeleton != null) text.Append(skeleton);
            else text.Append("xof 0303txt 0032\r\n\r\n");
            text.Append("Frame Body {\r\n FrameTransformMatrix {\r\n  ");
            text.Append("1.000000,0.000000,0.000000,0.000000,0.000000,1.000000,0.000000,0.000000,");
            text.Append("0.000000,0.000000,1.000000,0.000000,0.000000,0.000000,0.000000,1.000000;;\r\n }\r\n");
            for (int m = 0; m < parts.Count; ++m)
            {
                Part part = parts[m];
                text.Append("\r\n Mesh Body").Append(m == 0 ? "" : m.ToString(CultureInfo.InvariantCulture)).Append(" {\r\n");
                text.Append("  ").Append(part.Positions.Count).Append(";\r\n");
                Rows(text, part.Positions, "  ");
                text.Append("  ").Append(part.Faces.Count).Append(";\r\n");
                Faces(text, part.Faces, "  ");
                text.Append("\r\n  MeshNormals {\r\n   ").Append(part.Normals.Count).Append(";\r\n");
                Rows(text, part.Normals, "   ");
                text.Append("   ").Append(part.Faces.Count).Append(";\r\n");
                Faces(text, part.Faces, "   ");
                text.Append("  }\r\n\r\n  MeshTextureCoords {\r\n   ").Append(part.Uvs.Count).Append(";\r\n");
                Rows(text, part.Uvs, "   ");
                text.Append("  }\r\n");
                foreach (var skin in part.Skins)
                {
                    text.Append("\r\n  SkinWeights {\r\n   \"").Append(skin.Bone).Append("\";\r\n   ")
                        .Append(skin.Vertices.Count).Append(";\r\n");
                    for (int k = 0; k < skin.Vertices.Count; ++k)
                        text.Append("   ").Append(skin.Vertices[k]).Append(k + 1 < skin.Vertices.Count ? ",\r\n" : ";\r\n");
                    for (int k = 0; k < skin.Weights.Count; ++k)
                        text.Append("   ").Append(Number(skin.Weights[k])).Append(k + 1 < skin.Weights.Count ? ",\r\n" : ";\r\n");
                    text.Append("   ");
                    for (int k = 0; k < 16; ++k)
                        text.Append(Number(skin.Offset[k])).Append(k < 15 ? "," : ";;\r\n");
                    text.Append("  }\r\n");
                }
                text.Append(" }\r\n");
            }
            text.Append("}\r\n");
            return text.ToString();
        }

        private static void Rows(StringBuilder text, List<double[]> rows, string indent)
        {
            for (int r = 0; r < rows.Count; ++r)
            {
                text.Append(indent);
                foreach (double value in rows[r]) text.Append(Number(value)).Append(';');
                text.Append(r + 1 < rows.Count ? ",\r\n" : ";\r\n");
            }
        }

        private static void Faces(StringBuilder text, List<int[]> faces, string indent)
        {
            for (int f = 0; f < faces.Count; ++f)
            {
                text.Append(indent).Append("3;").Append(faces[f][0]).Append(',').Append(faces[f][1]).Append(',')
                    .Append(faces[f][2]).Append(f + 1 < faces.Count ? ";,\r\n" : ";;\r\n");
            }
        }

        // Fixed point as the stock files write it: the fork's runtime .X reader takes no exponents.
        internal static string Number(double value)
        {
            if (double.IsNaN(value) || double.IsInfinity(value)) return "0.000000";
            string text = value.ToString("0.000000##", CultureInfo.InvariantCulture);
            return text == "-0.000000" ? "0.000000" : text;
        }

        // A 4x4 matrix for column vectors (Assimp's convention). FBX and .X files store it column after column.
        private struct Mat
        {
            private double[] m; // row-major: m[row * 4 + column]

            internal static Mat Identity
            {
                get { return new Mat { m = new double[] { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }; }
            }

            internal static Mat FromFile(double[] file)
            {
                var output = new double[16];
                for (int k = 0; k < 16; ++k) output[(k % 4) * 4 + k / 4] = file[k];
                return new Mat { m = output };
            }

            internal double[] ToFile()
            {
                var file = new double[16];
                for (int k = 0; k < 16; ++k) file[k] = m[(k % 4) * 4 + k / 4];
                return file;
            }

            internal static Mat Translation(double[] t)
            {
                Mat output = Identity;
                output.m[3] = t[0]; output.m[7] = t[1]; output.m[11] = t[2];
                return output;
            }

            internal static Mat Scaling(double[] s)
            {
                Mat output = Identity;
                output.m[0] = s[0]; output.m[5] = s[1]; output.m[10] = s[2];
                return output;
            }

            // Euler XYZ (FBX eEulerXYZ): x applied first, so Rz * Ry * Rx.
            internal static Mat Euler(double[] degrees)
            {
                Func<int, double, Mat> axis = (which, angle) =>
                {
                    double c = Math.Cos(angle * Math.PI / 180), s = Math.Sin(angle * Math.PI / 180);
                    Mat r = Identity;
                    int a = (which + 1) % 3, b = (which + 2) % 3;
                    r.m[a * 4 + a] = c; r.m[a * 4 + b] = -s;
                    r.m[b * 4 + a] = s; r.m[b * 4 + b] = c;
                    return r;
                };
                return axis(2, degrees[2]) * axis(1, degrees[1]) * axis(0, degrees[0]);
            }

            public static Mat operator *(Mat a, Mat b)
            {
                var output = new double[16];
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                    {
                        double sum = 0;
                        for (int k = 0; k < 4; ++k) sum += a.m[r * 4 + k] * b.m[k * 4 + c];
                        output[r * 4 + c] = sum;
                    }
                return new Mat { m = output };
            }

            internal double[] Apply(double x, double y, double z, double w)
            {
                var v = new[] { x, y, z, w };
                var output = new double[3];
                for (int r = 0; r < 3; ++r)
                    output[r] = m[r * 4] * v[0] + m[r * 4 + 1] * v[1] + m[r * 4 + 2] * v[2] + m[r * 4 + 3] * v[3];
                return output;
            }

            // The upper 3x3 alone, for normals.
            internal Mat Linear()
            {
                Mat output = this;
                output.m = (double[])m.Clone();
                output.m[3] = output.m[7] = output.m[11] = 0;
                return output;
            }

            internal Mat Inverse()
            {
                var a = (double[])m.Clone();
                var inv = Identity.m;
                for (int c = 0; c < 4; ++c)
                {
                    int pivot = c;
                    for (int r = c + 1; r < 4; ++r)
                        if (Math.Abs(a[r * 4 + c]) > Math.Abs(a[pivot * 4 + c])) pivot = r;
                    if (Math.Abs(a[pivot * 4 + c]) < 1e-12) throw new InvalidDataException("An FBX transform cannot be inverted.");
                    for (int k = 0; k < 4; ++k)
                    {
                        double t = a[c * 4 + k]; a[c * 4 + k] = a[pivot * 4 + k]; a[pivot * 4 + k] = t;
                        t = inv[c * 4 + k]; inv[c * 4 + k] = inv[pivot * 4 + k]; inv[pivot * 4 + k] = t;
                    }
                    double scale = a[c * 4 + c];
                    for (int k = 0; k < 4; ++k) { a[c * 4 + k] /= scale; inv[c * 4 + k] /= scale; }
                    for (int r = 0; r < 4; ++r)
                    {
                        if (r == c) continue;
                        double factor = a[r * 4 + c];
                        for (int k = 0; k < 4; ++k) { a[r * 4 + k] -= factor * a[c * 4 + k]; inv[r * 4 + k] -= factor * inv[c * 4 + k]; }
                    }
                }
                return new Mat { m = inv };
            }
        }
    }

    internal sealed class FbxNode
    {
        internal string Name;
        internal readonly List<object> Props = new List<object>();
        internal readonly List<FbxNode> Children = new List<FbxNode>();

        internal FbxNode Child(string name)
        {
            foreach (var child in Children) if (child.Name == name) return child;
            return null;
        }

        internal IEnumerable<FbxNode> All(string name)
        {
            return Children.Where(child => child.Name == name);
        }
    }

    // FBX files as nodes (pzrbak_fbx.odin): binary ("Kaydara FBX Binary", node records with typed properties and
    // deflated arrays) or ASCII 7.x read into the same shape, with "Class::Name" as the binary "Name\0\1Class".
    // Scalars are long or double, strings string, arrays long[] or double[].
    internal static class FbxReader
    {
        private static readonly Encoding Latin1 = Encoding.GetEncoding(28591);
        private const int MaxArray = 64 << 20;

        internal static bool IsBinary(byte[] data)
        {
            return data.Length > 27 && Latin1.GetString(data, 0, 18) == "Kaydara FBX Binary";
        }

        internal static FbxNode Read(byte[] data)
        {
            return IsBinary(data) ? Binary(data) : Ascii(Encoding.UTF8.GetString(data));
        }

        private static FbxNode Binary(byte[] d)
        {
            uint version = BitConverter.ToUInt32(d, 23);
            bool wide = version >= 7500;
            var root = new FbxNode { Name = "" };
            int at = 27;
            for (FbxNode node; (node = Node(d, ref at, wide)) != null; )
                root.Children.Add(node);
            return root;
        }

        private static FbxNode Node(byte[] d, ref int at, bool wide)
        {
            int header = wide ? 25 : 13;
            if (at + header > d.Length) return null;
            ulong end = wide ? BitConverter.ToUInt64(d, at) : BitConverter.ToUInt32(d, at);
            ulong count = wide ? BitConverter.ToUInt64(d, at + 8) : BitConverter.ToUInt32(d, at + 4);
            int nameLength = d[at + header - 1];
            if (end == 0)
            {
                at += header;
                return null;
            }
            if (end > (ulong)d.Length || end <= (ulong)at || at + header + nameLength > d.Length)
                throw new InvalidDataException("An FBX node ends outside the file.");
            var node = new FbxNode { Name = Latin1.GetString(d, at + header, nameLength) };
            at += header + nameLength;
            for (ulong p = 0; p < count; ++p)
                node.Props.Add(Property(d, ref at));
            while ((ulong)at < end)
            {
                FbxNode child = Node(d, ref at, wide);
                if (child == null) break;
                node.Children.Add(child);
            }
            at = (int)end;
            return node;
        }

        private static void Need(byte[] d, int at, int count)
        {
            if (count < 0 || at + count > d.Length) throw new InvalidDataException("An FBX property ends outside the file.");
        }

        private static object Property(byte[] d, ref int at)
        {
            Need(d, at, 1);
            char type = (char)d[at++];
            switch (type)
            {
                case 'Y': Need(d, at, 2); at += 2; return (long)BitConverter.ToInt16(d, at - 2);
                case 'C': Need(d, at, 1); at += 1; return (long)d[at - 1];
                case 'I': Need(d, at, 4); at += 4; return (long)BitConverter.ToInt32(d, at - 4);
                case 'F': Need(d, at, 4); at += 4; return (double)BitConverter.ToSingle(d, at - 4);
                case 'D': Need(d, at, 8); at += 8; return BitConverter.ToDouble(d, at - 8);
                case 'L': Need(d, at, 8); at += 8; return BitConverter.ToInt64(d, at - 8);
                case 'S':
                case 'R':
                {
                    Need(d, at, 4);
                    int length = (int)BitConverter.ToUInt32(d, at);
                    at += 4;
                    Need(d, at, length);
                    string text = type == 'S' ? Latin1.GetString(d, at, length) : "";
                    at += length;
                    return text;
                }
                case 'f': case 'd': case 'l': case 'i': case 'b':
                    return Array(d, ref at, type);
                default:
                    throw new InvalidDataException("Unknown FBX property type " + (int)type + ".");
            }
        }

        private static object Array(byte[] d, ref int at, char type)
        {
            Need(d, at, 12);
            uint count = BitConverter.ToUInt32(d, at);
            uint encoding = BitConverter.ToUInt32(d, at + 4);
            int stored = (int)BitConverter.ToUInt32(d, at + 8);
            at += 12;
            Need(d, at, stored);
            int size = type == 'd' || type == 'l' ? 8 : type == 'b' ? 1 : 4;
            if (count > MaxArray) throw new InvalidDataException("An FBX array is too large.");
            var raw = new byte[checked((int)count * size)];
            if (encoding == 1)
            {
                if (stored < 2) throw new InvalidDataException("An FBX array's deflated data is empty.");
                using (var input = new MemoryStream(d, at + 2, stored - 2))
                using (var inflate = new DeflateStream(input, CompressionMode.Decompress))
                {
                    int read = 0;
                    while (read < raw.Length)
                    {
                        int n = inflate.Read(raw, read, raw.Length - read);
                        if (n <= 0) break;
                        read += n;
                    }
                    if (read != raw.Length) throw new InvalidDataException("An FBX array is shorter than its count.");
                }
            }
            else
            {
                if (stored != raw.Length) throw new InvalidDataException("An FBX array's size does not match its count.");
                Buffer.BlockCopy(d, at, raw, 0, stored);
            }
            at += stored;
            if (type == 'f' || type == 'd')
            {
                var values = new double[count];
                for (int k = 0; k < values.Length; ++k)
                    values[k] = type == 'd' ? BitConverter.ToDouble(raw, k * 8) : BitConverter.ToSingle(raw, k * 4);
                return values;
            }
            var integers = new long[count];
            for (int k = 0; k < integers.Length; ++k)
                integers[k] = type == 'l' ? BitConverter.ToInt64(raw, k * 8) : type == 'i' ? BitConverter.ToInt32(raw, k * 4) : raw[k];
            return integers;
        }

        private enum Kind { Key, Text, Number, Count, Comma, Open, Close }

        private struct Token
        {
            internal Kind Kind;
            internal string Text;
            internal object Value;
        }

        private static FbxNode Ascii(string text)
        {
            var tokens = new List<Token>();
            int i = 0, n = text.Length;
            while (i < n)
            {
                char c = text[i];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
                if (c == ';') { int e = text.IndexOf('\n', i); i = e < 0 ? n : e; continue; }
                if (c == '{') { tokens.Add(new Token { Kind = Kind.Open }); ++i; continue; }
                if (c == '}') { tokens.Add(new Token { Kind = Kind.Close }); ++i; continue; }
                if (c == ',') { tokens.Add(new Token { Kind = Kind.Comma }); ++i; continue; }
                if (c == '"')
                {
                    int e = text.IndexOf('"', i + 1);
                    if (e < 0) throw new InvalidDataException("An FBX string is not closed.");
                    tokens.Add(new Token { Kind = Kind.Text, Text = AsciiName(text.Substring(i + 1, e - i - 1)) });
                    i = e + 1;
                    continue;
                }
                if (c == '*')
                {
                    int e = i + 1;
                    while (e < n && char.IsDigit(text[e])) ++e;
                    tokens.Add(new Token { Kind = Kind.Count });
                    i = e;
                    continue;
                }
                int j = i;
                while (j < n && " \t\r\n,{}:\"".IndexOf(text[j]) < 0) ++j;
                string word = text.Substring(i, j - i);
                long integer;
                double real;
                if (j < n && text[j] == ':')
                {
                    tokens.Add(new Token { Kind = Kind.Key, Text = word });
                    ++j;
                }
                else if (long.TryParse(word, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out integer))
                    tokens.Add(new Token { Kind = Kind.Number, Value = integer });
                else if (double.TryParse(word, NumberStyles.Float, CultureInfo.InvariantCulture, out real))
                    tokens.Add(new Token { Kind = Kind.Number, Value = real });
                else
                    tokens.Add(new Token { Kind = Kind.Text, Text = word });
                i = Math.Max(j, i + 1);
            }
            var root = new FbxNode { Name = "" };
            int at = 0;
            root.Children.AddRange(AsciiNodes(tokens, ref at));
            return root;
        }

        private static string AsciiName(string value)
        {
            int split = value.IndexOf("::", StringComparison.Ordinal);
            return split < 0 ? value : value.Substring(split + 2) + "\0\u0001" + value.Substring(0, split);
        }

        private static List<FbxNode> AsciiNodes(List<Token> tokens, ref int at)
        {
            var nodes = new List<FbxNode>();
            while (at < tokens.Count && tokens[at].Kind != Kind.Close)
            {
                if (tokens[at].Kind != Kind.Key) { ++at; continue; }
                var node = new FbxNode { Name = tokens[at++].Text };
                bool array = false;
                while (at < tokens.Count)
                {
                    Token t = tokens[at];
                    if (t.Kind == Kind.Count) array = true;
                    else if (t.Kind == Kind.Text) node.Props.Add(t.Text);
                    else if (t.Kind == Kind.Number) node.Props.Add(t.Value);
                    else if (t.Kind != Kind.Comma) break;
                    ++at;
                }
                if (at < tokens.Count && tokens[at].Kind == Kind.Open)
                {
                    ++at;
                    List<FbxNode> children = AsciiNodes(tokens, ref at);
                    ++at;
                    if (array)
                    {
                        FbxNode values = children.FirstOrDefault(child => child.Name == "a");
                        var list = values == null ? new List<object>() : values.Props;
                        if (list.All(v => v is long)) node.Props.Add(list.Select(v => (long)v).ToArray());
                        else node.Props.Add(list.Select(v => v is long ? (double)(long)v : v is double ? (double)v : 0.0).ToArray());
                    }
                    else
                        node.Children.AddRange(children);
                }
                nodes.Add(node);
            }
            return nodes;
        }
    }
}
