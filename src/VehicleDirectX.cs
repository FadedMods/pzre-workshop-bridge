using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;

namespace PzreWorkshopBridge
{
    internal static class VehicleDirectX
    {
        private const int MaxElements = 2000000;
        private static readonly CultureInfo Culture = CultureInfo.InvariantCulture;
        private static readonly Encoding Utf8 = new UTF8Encoding(false);

        private sealed class Faces
        {
            internal readonly int[] Starts;
            internal readonly List<int> Indices;

            internal Faces(int count)
            {
                Starts = new int[count + 1];
                Indices = new List<int>(count * 3);
            }
        }

        private sealed class Reader
        {
            private readonly string text;
            private int offset;

            internal Reader(string text)
            {
                this.text = text;
                if (Next() != "xof" || Next() != "0303txt" || Next() != "0032")
                    throw InvalidMesh();
                string block = Next();
                while (block == "template" || block == "Header")
                {
                    Open();
                    Skip();
                    block = Next();
                }
                if (block != "Mesh")
                    throw InvalidMesh();
                Open();
            }

            internal string Next()
            {
                while (offset < text.Length)
                {
                    char c = text[offset];
                    if (char.IsWhiteSpace(c) || c == ',' || c == ';')
                        ++offset;
                    else if (c == '#' || (c == '/' && offset + 1 < text.Length && text[offset + 1] == '/'))
                    {
                        int newline = text.IndexOf('\n', offset);
                        offset = newline < 0 ? text.Length : newline + 1;
                    }
                    else
                        break;
                }
                if (offset == text.Length)
                    return null;
                int start = offset++;
                char first = text[start];
                if (first == '{' || first == '}')
                    return first == '{' ? "{" : "}";
                if (first == '"')
                {
                    while (offset < text.Length)
                    {
                        char c = text[offset++];
                        if (c == '"')
                            return text.Substring(start, offset - start);
                        if (c == '\\' && offset < text.Length)
                            ++offset;
                    }
                    throw InvalidMesh();
                }
                while (offset < text.Length)
                {
                    char c = text[offset];
                    if (char.IsWhiteSpace(c) || c == ',' || c == ';' || c == '{' || c == '}')
                        break;
                    if (offset - start > 127)
                        throw InvalidMesh();
                    ++offset;
                }
                return text.Substring(start, offset - start);
            }

            internal void Open()
            {
                string token = Next();
                if (token != "{" && (token == null || token == "}" || Next() != "{"))
                    throw InvalidMesh();
            }

            internal void Close()
            {
                if (Next() != "}")
                    throw InvalidMesh();
            }

            private void Skip()
            {
                int depth = 1;
                while (depth > 0)
                {
                    string token = Next();
                    if (token == null)
                        throw InvalidMesh();
                    if (token == "{")
                        ++depth;
                    else if (token == "}")
                        --depth;
                }
            }

            private int Count(int minimum, int maximum)
            {
                int value;
                if (!int.TryParse(Next(), NumberStyles.None, Culture, out value) || value < minimum || value > maximum)
                    throw InvalidMesh();
                return value;
            }

            internal float[] Coordinates(int stride)
            {
                var values = new float[Count(1, MaxElements) * stride];
                for (int i = 0; i < values.Length; ++i)
                {
                    if (!float.TryParse(Next(), NumberStyles.Float, Culture, out values[i]) ||
                        float.IsNaN(values[i]) || float.IsInfinity(values[i]))
                        throw InvalidMesh();
                }
                return values;
            }

            internal Faces FaceIndices(int vertices)
            {
                int count = Count(1, MaxElements);
                var faces = new Faces(count);
                for (int face = 0; face < count; ++face)
                {
                    int corners = Count(3, 16);
                    for (int corner = 0; corner < corners; ++corner)
                        faces.Indices.Add(Count(0, vertices - 1));
                    faces.Starts[face + 1] = faces.Indices.Count;
                }
                return faces;
            }

            internal void MaterialList(Faces faces)
            {
                int materials = Count(1, 1);
                int count = Count(1, faces.Starts.Length - 1);
                if (count != 1 && count != faces.Starts.Length - 1)
                    throw InvalidMesh();
                for (int i = 0; i < count; ++i)
                    Count(0, materials - 1);
                Skip();
            }
        }

        private static InvalidDataException InvalidMesh()
        {
            return new InvalidDataException("The DirectX vehicle mesh is not a single static textured surface.");
        }

        internal static bool Convert(string source, string target, string name, bool invertX)
        {
            // Keep old text vertex layout and transform conventions at the baker boundary.
            if (new FileInfo(source).Length > 128L * 1024 * 1024)
                return false;
            try
            {
                var sourceMesh = new Reader(File.ReadAllText(source));
                float[] points = sourceMesh.Coordinates(3);
                Faces pointsOnFaces = sourceMesh.FaceIndices(points.Length / 3);
                float[] normals = null;
                Faces normalsOnFaces = null;
                float[] uv = null;
                for (string block = sourceMesh.Next(); block != "}"; block = sourceMesh.Next())
                {
                    sourceMesh.Open();
                    if (block == "MeshNormals" && normals == null)
                    {
                        normals = sourceMesh.Coordinates(3);
                        normalsOnFaces = sourceMesh.FaceIndices(normals.Length / 3);
                        sourceMesh.Close();
                    }
                    else if (block == "MeshTextureCoords" && uv == null)
                    {
                        uv = sourceMesh.Coordinates(2);
                        sourceMesh.Close();
                    }
                    else if (block == "MeshMaterialList")
                        sourceMesh.MaterialList(pointsOnFaces);
                    else
                        throw InvalidMesh();
                }
                if (sourceMesh.Next() != null || normals == null || uv == null || uv.Length / 2 != points.Length / 3 ||
                    !pointsOnFaces.Starts.SequenceEqual(normalsOnFaces.Starts))
                    throw InvalidMesh();

                Directory.CreateDirectory(Path.GetDirectoryName(target));
                using (var output = new StreamWriter(target, false, Utf8, 65536))
                {
                    output.NewLine = "\n";
                    Write(output, name, points, normals, uv, pointsOnFaces, normalsOnFaces, invertX);
                }
                return true;
            }
            catch (InvalidDataException)
            {
                return false;
            }
        }

        private static void Write(StreamWriter output, string name, float[] points, float[] normals, float[] uv,
            Faces pointFaces, Faces normalFaces, bool invertX)
        {
            int count = points.Length / 3;
            List<int> faces = pointFaces.Indices;
            List<long> vertices = null;
            if (points.Length != normals.Length || !faces.SequenceEqual(normalFaces.Indices))
            {
                var index = new Dictionary<long, int>();
                vertices = new List<long>();
                faces = new List<int>(faces.Count);
                for (int corner = 0; corner < pointFaces.Indices.Count; ++corner)
                {
                    long key = ((long)pointFaces.Indices[corner] << 32) | (uint)normalFaces.Indices[corner];
                    int id;
                    if (!index.TryGetValue(key, out id))
                    {
                        id = vertices.Count;
                        index.Add(key, id);
                        vertices.Add(key);
                    }
                    faces.Add(id);
                }
                count = vertices.Count;
            }

            output.WriteLine("# Project Zomboid Mesh\n# File Version:\n1.00000000\n# Model Name:");
            output.WriteLine(name);
            output.WriteLine("# Vertex Stride Element Count:\n3\n# Vertex Stride Size (in bytes):\n76");
            output.WriteLine("# Vertex Stride Data:\n# (Int)    Offset\n# (String) Type\n0\nVertexArray\n12\nNormalArray\n24\nTextureCoordArray");
            output.WriteLine("# Vertex Count:");
            output.WriteLine(count.ToString(Culture));
            output.WriteLine("# Vertex Buffer:");
            for (int vertex = 0; vertex < count; ++vertex)
            {
                int point = vertices == null ? vertex : (int)(vertices[vertex] >> 32);
                int normal = vertices == null ? vertex : (int)vertices[vertex];
                WriteVector(output, points, point, invertX);
                WriteVector(output, normals, normal, invertX);
                output.WriteLine(string.Format(Culture, "{0:R}, {1:R}", uv[point * 2], 1f - uv[point * 2 + 1]));
            }
            output.WriteLine("# Number of Faces:");
            output.WriteLine((faces.Count - (pointFaces.Starts.Length - 1) * 2).ToString(Culture));
            output.WriteLine("# Face Data:");
            for (int face = 1; face < pointFaces.Starts.Length; ++face)
            {
                int first = pointFaces.Starts[face - 1];
                for (int corner = first + 2; corner < pointFaces.Starts[face]; ++corner)
                {
                    int second = invertX ? faces[corner] : faces[corner - 1];
                    int third = invertX ? faces[corner - 1] : faces[corner];
                    output.WriteLine(string.Format(Culture, "{0}, {1}, {2}", faces[first], second, third));
                }
            }
        }

        private static void WriteVector(StreamWriter output, float[] values, int index, bool invertX)
        {
            int at = index * 3;
            output.WriteLine(string.Format(Culture, "{0:R}, {1:R}, {2:R}",
                invertX ? -values[at] : values[at], values[at + 1], values[at + 2]));
        }
    }
}
