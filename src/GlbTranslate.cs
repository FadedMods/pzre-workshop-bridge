using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Web.Script.Serialization;

namespace PzreWorkshopBridge
{
    // Pure C# glTF 2.0 binary (.glb) -> DirectX text (.x) translator for pzrbak.
    // Build 42 mods (e.g. Guns of Marz) ship hundreds of .glb weapon/magazine/attachment meshes;
    // pzrbak only reads text .X without comments, so translating .glb -> .x unlocks 3D rendering
    // in weapons.imsh.cbor, world_models.wmdl.cbor, bag_models.zmsh.cbor, and wardrobe.zmsh.cbor.
    internal static class GlbTranslate
    {
        private const uint GlbMagic = 0x46546C67u; // "glTF"
        private const uint ChunkJson = 0x4E4F534Au; // "JSON"
        private const uint ChunkBin = 0x004E4942u;  // "BIN\0"
        private static readonly Encoding Latin1 = Encoding.GetEncoding(28591);

        internal static bool IsGlb(byte[] data)
        {
            return data != null && data.Length >= 20 && BitConverter.ToUInt32(data, 0) == GlbMagic;
        }

        internal static byte[] GlbToX(byte[] data, out string problem)
        {
            problem = null;
            try
            {
                if (!IsGlb(data))
                    throw new InvalidDataException("Not a binary glTF (.glb) file.");
                uint version = BitConverter.ToUInt32(data, 4);
                if (version != 2)
                    throw new InvalidDataException("Unsupported glTF version " + version + ".");

                string jsonText = null;
                byte[] bin = null;
                int pos = 12;
                while (pos + 8 <= data.Length)
                {
                    int len = (int)BitConverter.ToUInt32(data, pos);
                    uint type = BitConverter.ToUInt32(data, pos + 4);
                    pos += 8;
                    if (len < 0 || pos + len > data.Length) break;
                    if (type == ChunkJson && jsonText == null)
                        jsonText = Encoding.UTF8.GetString(data, pos, len);
                    else if (type == ChunkBin && bin == null)
                    {
                        bin = new byte[len];
                        Buffer.BlockCopy(data, pos, bin, 0, len);
                    }
                    pos += len;
                }
                if (string.IsNullOrEmpty(jsonText))
                    throw new InvalidDataException("The GLB file has no JSON chunk.");
                if (bin == null) bin = new byte[0];

                var ser = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                var root = ser.DeserializeObject(jsonText) as Dictionary<string, object>;
                if (root == null)
                    throw new InvalidDataException("The GLB JSON root is invalid.");

                var accessors = GetList(root, "accessors");
                var bufferViews = GetList(root, "bufferViews");
                var meshes = GetList(root, "meshes");
                var nodes = GetList(root, "nodes");
                if (meshes == null || meshes.Count == 0)
                    throw new InvalidDataException("The GLB file has no meshes.");

                // Compute world transform for each node (if nodes exist), else identity for each mesh.
                var meshInstances = new List<KeyValuePair<int, double[]>>();
                if (nodes != null && nodes.Count > 0)
                {
                    var hasParent = new bool[nodes.Count];
                    foreach (object nObj in nodes)
                    {
                        var nd = nObj as Dictionary<string, object>;
                        var children = GetList(nd, "children");
                        if (children != null)
                        {
                            foreach (object cObj in children)
                            {
                                int ci = AsInt(cObj, -1);
                                if (ci >= 0 && ci < nodes.Count) hasParent[ci] = true;
                            }
                        }
                    }
                    var visited = new bool[nodes.Count];
                    for (int ni = 0; ni < nodes.Count; ni++)
                    {
                        if (!hasParent[ni])
                            WalkNode(nodes, ni, Identity(), visited, meshInstances);
                    }
                    for (int ni = 0; ni < nodes.Count; ni++)
                    {
                        if (!visited[ni])
                            WalkNode(nodes, ni, Identity(), visited, meshInstances);
                    }
                }
                if (meshInstances.Count == 0)
                {
                    for (int mi = 0; mi < meshes.Count; mi++)
                        meshInstances.Add(new KeyValuePair<int, double[]>(mi, Identity()));
                }

                var sb = new StringBuilder(16384);
                sb.Append("xof 0303txt 0032\r\n\r\nFrame Root {\r\n FrameTransformMatrix {\r\n  ");
                sb.Append("1.000000,0.000000,0.000000,0.000000,0.000000,1.000000,0.000000,0.000000,");
                sb.Append("0.000000,0.000000,1.000000,0.000000,0.000000,0.000000,0.000000,1.000000;;\r\n }\r\n");

                int partCount = 0;
                foreach (var inst in meshInstances)
                {
                    if (inst.Key < 0 || inst.Key >= meshes.Count) continue;
                    var meshDict = meshes[inst.Key] as Dictionary<string, object>;
                    var prims = GetList(meshDict, "primitives");
                    if (prims == null) continue;
                    double[] mat = inst.Value;
                    double det = Det3(mat);

                    foreach (object pObj in prims)
                    {
                        var prim = pObj as Dictionary<string, object>;
                        if (prim == null) continue;
                        int mode = AsInt(GetVal(prim, "mode"), 4);
                        if (mode != 4) continue; // TRIANGLES only
                        var attrs = GetVal(prim, "attributes") as Dictionary<string, object>;
                        if (attrs == null) continue;
                        int posAcc = AsInt(GetVal(attrs, "POSITION"), -1);
                        if (posAcc < 0) continue;
                        int nrmAcc = AsInt(GetVal(attrs, "NORMAL"), -1);
                        int uvAcc = AsInt(GetVal(attrs, "TEXCOORD_0"), -1);
                        int idxAcc = AsInt(GetVal(prim, "indices"), -1);

                        var rawPos = ReadFloatVecs(accessors, bufferViews, bin, posAcc, 3);
                        if (rawPos == null || rawPos.Count < 3) continue;
                        var rawNrm = nrmAcc >= 0 ? ReadFloatVecs(accessors, bufferViews, bin, nrmAcc, 3) : null;
                        var rawUv = uvAcc >= 0 ? ReadFloatVecs(accessors, bufferViews, bin, uvAcc, 2) : null;
                        var indices = idxAcc >= 0 ? ReadIndices(accessors, bufferViews, bin, idxAcc) : null;

                        int vCount = rawPos.Count;
                        var positions = new List<double[]>(vCount);
                        var normals = new List<double[]>(vCount);
                        var uvs = new List<double[]>(vCount);

                        for (int v = 0; v < vCount; v++)
                        {
                            double[] p = TransformPoint(mat, rawPos[v][0], rawPos[v][1], rawPos[v][2]);
                            // Mirror Z to match Assimp .X importer + MakeLeftHanded convention (same as ModelTranslate.FbxToX).
                            positions.Add(new[] { p[0], p[1], -p[2] });

                            if (rawNrm != null && v < rawNrm.Count)
                            {
                                double[] n = TransformNormal(mat, rawNrm[v][0], rawNrm[v][1], rawNrm[v][2]);
                                normals.Add(new[] { n[0], n[1], -n[2] });
                            }
                            else
                            {
                                normals.Add(new[] { 0.0, 1.0, 0.0 });
                            }

                            if (rawUv != null && v < rawUv.Count)
                                uvs.Add(new[] { rawUv[v][0], rawUv[v][1] });
                            else
                                uvs.Add(new[] { 0.0, 0.0 });
                        }

                        var faces = new List<int[]>();
                        bool flip = det >= 0; // Z mirror flips handedness when det > 0
                        if (indices != null)
                        {
                            for (int k = 0; k + 2 < indices.Count; k += 3)
                            {
                                int a = indices[k], b = indices[k + 1], c = indices[k + 2];
                                if (a < 0 || a >= vCount || b < 0 || b >= vCount || c < 0 || c >= vCount) continue;
                                faces.Add(flip ? new[] { a, c, b } : new[] { a, b, c });
                            }
                        }
                        else
                        {
                            for (int k = 0; k + 2 < vCount; k += 3)
                                faces.Add(flip ? new[] { k, k + 2, k + 1 } : new[] { k, k + 1, k + 2 });
                        }
                        if (faces.Count == 0) continue;

                        sb.Append("\r\n Mesh Body").Append(partCount == 0 ? "" : partCount.ToString(CultureInfo.InvariantCulture)).Append(" {\r\n");
                        sb.Append("  ").Append(positions.Count).Append(";\r\n");
                        WriteRows(sb, positions, "  ");
                        sb.Append("  ").Append(faces.Count).Append(";\r\n");
                        WriteFaces(sb, faces, "  ");
                        sb.Append("\r\n  MeshNormals {\r\n   ").Append(normals.Count).Append(";\r\n");
                        WriteRows(sb, normals, "   ");
                        sb.Append("   ").Append(faces.Count).Append(";\r\n");
                        WriteFaces(sb, faces, "   ");
                        sb.Append("  }\r\n\r\n  MeshTextureCoords {\r\n   ").Append(uvs.Count).Append(";\r\n");
                        WriteRows(sb, uvs, "   ");
                        sb.Append("  }\r\n }\r\n");
                        partCount++;
                    }
                }

                if (partCount == 0)
                    throw new InvalidDataException("The GLB file has no triangle primitives.");
                sb.Append("}\r\n");

                byte[] text = Latin1.GetBytes(sb.ToString());
                problem = ModelTranslate.CheckX(text);
                return problem == null ? text : null;
            }
            catch (Exception error)
            {
                problem = error.Message;
                return null;
            }
        }

        private static void WriteRows(StringBuilder sb, List<double[]> rows, string indent)
        {
            for (int r = 0; r < rows.Count; r++)
            {
                sb.Append(indent);
                double[] row = rows[r];
                for (int c = 0; c < row.Length; c++)
                    sb.Append(ModelTranslate.Number(row[c])).Append(';');
                sb.Append(r + 1 < rows.Count ? ",\r\n" : ";\r\n");
            }
        }

        private static void WriteFaces(StringBuilder sb, List<int[]> faces, string indent)
        {
            for (int f = 0; f < faces.Count; f++)
            {
                int[] tri = faces[f];
                sb.Append(indent).Append("3;").Append(tri[0]).Append(',').Append(tri[1]).Append(',').Append(tri[2])
                  .Append(f + 1 < faces.Count ? ";,\r\n" : ";;\r\n");
            }
        }

        private static void WalkNode(ArrayList nodes, int idx, double[] parentMat, bool[] visited,
            List<KeyValuePair<int, double[]>> output)
        {
            if (idx < 0 || idx >= nodes.Count || visited[idx]) return;
            visited[idx] = true;
            var nd = nodes[idx] as Dictionary<string, object>;
            if (nd == null) return;
            double[] local = NodeMatrix(nd);
            double[] world = Mul(parentMat, local);
            int mi = AsInt(GetVal(nd, "mesh"), -1);
            if (mi >= 0)
                output.Add(new KeyValuePair<int, double[]>(mi, world));
            var children = GetList(nd, "children");
            if (children != null)
            {
                foreach (object c in children)
                    WalkNode(nodes, AsInt(c, -1), world, visited, output);
            }
        }

        private static double[] NodeMatrix(Dictionary<string, object> nd)
        {
            var matList = GetList(nd, "matrix");
            if (matList != null && matList.Count == 16)
            {
                // glTF matrices are column-major; convert to row-major.
                var m = new double[16];
                for (int k = 0; k < 16; k++)
                    m[(k % 4) * 4 + (k / 4)] = AsDouble(matList[k], 0);
                return m;
            }
            double tx = 0, ty = 0, tz = 0;
            var tList = GetList(nd, "translation");
            if (tList != null && tList.Count >= 3) { tx = AsDouble(tList[0], 0); ty = AsDouble(tList[1], 0); tz = AsDouble(tList[2], 0); }
            double sx = 1, sy = 1, sz = 1;
            var sList = GetList(nd, "scale");
            if (sList != null && sList.Count >= 3) { sx = AsDouble(sList[0], 1); sy = AsDouble(sList[1], 1); sz = AsDouble(sList[2], 1); }
            double qx = 0, qy = 0, qz = 0, qw = 1;
            var rList = GetList(nd, "rotation");
            if (rList != null && rList.Count >= 4) { qx = AsDouble(rList[0], 0); qy = AsDouble(rList[1], 0); qz = AsDouble(rList[2], 0); qw = AsDouble(rList[3], 1); }

            double xx = qx * qx, yy = qy * qy, zz = qz * qz;
            double xy = qx * qy, xz = qx * qz, yz = qy * qz;
            double wx = qw * qx, wy = qw * qy, wz = qw * qz;
            return new double[] {
                (1 - 2 * (yy + zz)) * sx, (2 * (xy - wz)) * sy,       (2 * (xz + wy)) * sz,       tx,
                (2 * (xy + wz)) * sx,     (1 - 2 * (xx + zz)) * sy,   (2 * (yz - wx)) * sz,       ty,
                (2 * (xz - wy)) * sx,     (2 * (yz + wx)) * sy,       (1 - 2 * (xx + yy)) * sz,   tz,
                0,                        0,                          0,                          1
            };
        }

        private static double[] Identity()
        {
            return new double[] { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        }

        private static double[] Mul(double[] a, double[] b)
        {
            var r = new double[16];
            for (int row = 0; row < 4; row++)
                for (int col = 0; col < 4; col++)
                    r[row * 4 + col] = a[row * 4] * b[col] + a[row * 4 + 1] * b[4 + col] +
                        a[row * 4 + 2] * b[8 + col] + a[row * 4 + 3] * b[12 + col];
            return r;
        }

        private static double Det3(double[] m)
        {
            return m[0] * (m[5] * m[10] - m[6] * m[9]) -
                   m[1] * (m[4] * m[10] - m[6] * m[8]) +
                   m[2] * (m[4] * m[9] - m[5] * m[8]);
        }

        private static double[] TransformPoint(double[] m, double x, double y, double z)
        {
            return new[] {
                m[0] * x + m[1] * y + m[2] * z + m[3],
                m[4] * x + m[5] * y + m[6] * z + m[7],
                m[8] * x + m[9] * y + m[10] * z + m[11]
            };
        }

        private static double[] TransformNormal(double[] m, double x, double y, double z)
        {
            double nx = m[0] * x + m[1] * y + m[2] * z;
            double ny = m[4] * x + m[5] * y + m[6] * z;
            double nz = m[8] * x + m[9] * y + m[10] * z;
            double len = Math.Sqrt(nx * nx + ny * ny + nz * nz);
            return len > 1e-9 ? new[] { nx / len, ny / len, nz / len } : new[] { 0.0, 1.0, 0.0 };
        }

        private static List<double[]> ReadFloatVecs(ArrayList accessors, ArrayList bufferViews, byte[] bin, int accIdx, int comps)
        {
            if (accessors == null || bufferViews == null || accIdx < 0 || accIdx >= accessors.Count) return null;
            var acc = accessors[accIdx] as Dictionary<string, object>;
            if (acc == null) return null;
            int bvIdx = AsInt(GetVal(acc, "bufferView"), -1);
            int count = AsInt(GetVal(acc, "count"), 0);
            int compType = AsInt(GetVal(acc, "componentType"), 5126);
            int accOff = AsInt(GetVal(acc, "byteOffset"), 0);
            if (bvIdx < 0 || bvIdx >= bufferViews.Count || count <= 0) return null;
            var bv = bufferViews[bvIdx] as Dictionary<string, object>;
            if (bv == null) return null;
            int bvOff = AsInt(GetVal(bv, "byteOffset"), 0);
            int compBytes = CompSize(compType);
            int stride = AsInt(GetVal(bv, "byteStride"), comps * compBytes);
            if (stride < comps * compBytes) stride = comps * compBytes;
            int start = bvOff + accOff;
            if (start < 0 || start + (count - 1) * stride + comps * compBytes > bin.Length) return null;

            var list = new List<double[]>(count);
            for (int i = 0; i < count; i++)
            {
                int o = start + i * stride;
                var v = new double[comps];
                for (int c = 0; c < comps; c++)
                    v[c] = ReadComp(bin, o + c * compBytes, compType);
                list.Add(v);
            }
            return list;
        }

        private static List<int> ReadIndices(ArrayList accessors, ArrayList bufferViews, byte[] bin, int accIdx)
        {
            if (accessors == null || bufferViews == null || accIdx < 0 || accIdx >= accessors.Count) return null;
            var acc = accessors[accIdx] as Dictionary<string, object>;
            if (acc == null) return null;
            int bvIdx = AsInt(GetVal(acc, "bufferView"), -1);
            int count = AsInt(GetVal(acc, "count"), 0);
            int compType = AsInt(GetVal(acc, "componentType"), 5123);
            int accOff = AsInt(GetVal(acc, "byteOffset"), 0);
            if (bvIdx < 0 || bvIdx >= bufferViews.Count || count <= 0) return null;
            var bv = bufferViews[bvIdx] as Dictionary<string, object>;
            if (bv == null) return null;
            int bvOff = AsInt(GetVal(bv, "byteOffset"), 0);
            int compBytes = CompSize(compType);
            int stride = AsInt(GetVal(bv, "byteStride"), compBytes);
            if (stride < compBytes) stride = compBytes;
            int start = bvOff + accOff;
            if (start < 0 || start + (count - 1) * stride + compBytes > bin.Length) return null;

            var list = new List<int>(count);
            for (int i = 0; i < count; i++)
            {
                int o = start + i * stride;
                int val;
                if (compType == 5121) val = bin[o];
                else if (compType == 5123) val = BitConverter.ToUInt16(bin, o);
                else if (compType == 5125) val = (int)BitConverter.ToUInt32(bin, o);
                else val = BitConverter.ToInt16(bin, o);
                list.Add(val);
            }
            return list;
        }

        private static int CompSize(int t)
        {
            if (t == 5120 || t == 5121) return 1;
            if (t == 5122 || t == 5123) return 2;
            return 4;
        }

        private static double ReadComp(byte[] bin, int o, int t)
        {
            if (t == 5126) return BitConverter.ToSingle(bin, o);
            if (t == 5121) return bin[o] / 255.0;
            if (t == 5120) return Math.Max(-1.0, (sbyte)bin[o] / 127.0);
            if (t == 5123) return BitConverter.ToUInt16(bin, o) / 65535.0;
            if (t == 5122) return Math.Max(-1.0, BitConverter.ToInt16(bin, o) / 32767.0);
            return BitConverter.ToUInt32(bin, o);
        }

        private static object GetVal(Dictionary<string, object> d, string k)
        {
            object v;
            return d != null && d.TryGetValue(k, out v) ? v : null;
        }

        private static ArrayList GetList(Dictionary<string, object> d, string k)
        {
            object v = GetVal(d, k);
            if (v is ArrayList) return (ArrayList)v;
            if (v is object[]) return new ArrayList((object[])v);
            return null;
        }

        private static int AsInt(object v, int fallback)
        {
            if (v == null) return fallback;
            try { return Convert.ToInt32(v, CultureInfo.InvariantCulture); }
            catch { return fallback; }
        }

        private static double AsDouble(object v, double fallback)
        {
            if (v == null) return fallback;
            try { return Convert.ToDouble(v, CultureInfo.InvariantCulture); }
            catch { return fallback; }
        }
    }
}
