#include "directx_mesh.hpp"
#include <array>
#include <charconv>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace pzre {
namespace {
// The installed skeletal meshes use text DirectX files. Read their bind-pose
// surface and preserve the UVs and the normals assigned to each face corner.
class XMeshReader {
public:
    explicit XMeshReader(std::string_view text) : input(text) {}

    bool readMesh(DirectXMesh& result)
    {
        if (input.compare(0, 12, "xof 0303txt ") != 0 || !enter("Mesh"))
            return false;
        std::vector<AnimalPoint> points;
        std::vector<AnimalPoint> normals;
        std::vector<MeshUv> uv;
        std::vector<uint32_t> pointIndices;
        std::vector<uint32_t> normalIndices;
        if (!readCoordinates(points) || !readFaces(points.size(), pointIndices) ||
            !enter("MeshNormals") || !readCoordinates(normals) || !readFaces(normals.size(), normalIndices) ||
            !enter("MeshTextureCoords") || !readCoordinates(uv) || uv.size() != points.size() ||
            pointIndices.size() != normalIndices.size())
            return false;

        result.sourceCount = points.size();
        if (points.size() == normals.size() && pointIndices == normalIndices) {
            result.positions = std::move(points);
            result.normals = std::move(normals);
            result.uv = std::move(uv);
            result.triangles = std::move(pointIndices);
            return true;
        }
        for (size_t corner = 0; corner < pointIndices.size(); ++corner) {
            const auto point = pointIndices[corner];
            const auto normal = normalIndices[corner];
            const uint64_t key = (static_cast<uint64_t>(point) << 32) | normal;
            const auto entry = vertices.emplace(key, static_cast<uint32_t>(result.positions.size()));
            if (entry.second) {
                result.positions.push_back(points[point]);
                result.normals.push_back(normals[normal]);
                result.uv.push_back(uv[point]);
                result.sourceIndices.push_back(point);
            }
            result.triangles.push_back(entry.first->second);
        }
        return true;
    }

private:
    std::string_view input;
    std::unordered_map<uint64_t, uint32_t> vertices;

    bool enter(std::string_view name)
    {
        // Match an actual instance. DirectX template declarations use the
        // same names prefixed with "template".
        size_t start = 0;
        while (start < input.size()) {
            const auto end = input.find('\n', start);
            const auto line = input.substr(start, end == std::string_view::npos ? end : end - start);
            const auto begin = line.find_first_not_of(" \t\r");
            if (begin != std::string_view::npos && line.substr(begin, name.size()) == name) {
                const auto rest = line.substr(begin + name.size());
                if (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' || rest.front() == '{')) {
                    const auto brace = rest.find('{');
                    if (brace != std::string_view::npos) {
                        input.remove_prefix(start + begin + name.size() + brace + 1);
                        return true;
                    }
                }
            }
            if (end == std::string_view::npos)
                break;
            start = end + 1;
        }
        return false;
    }

    template<typename T>
    bool read(T& value)
    {
        const auto start = input.find_first_not_of(" ,;\r\n\t");
        if (start == std::string_view::npos)
            return false;
        input.remove_prefix(start + static_cast<size_t>(input[start] == '+'));
        const auto result = std::from_chars(input.data(), input.data() + input.size(), value);
        if (result.ec != std::errc{})
            return false;
        input.remove_prefix(static_cast<size_t>(result.ptr - input.data()));
        return true;
    }

    template<typename T>
    bool readCoordinates(std::vector<T>& output)
    {
        uint32_t count = 0;
        if (!read(count) || !count || count > 65535)
            return false;
        output.resize(count);
        for (auto& entry : output) {
            if (!read(entry.x) || !read(entry.y) || !std::isfinite(entry.x) || !std::isfinite(entry.y))
                return false;
            if constexpr (sizeof(T) == sizeof(AnimalPoint)) {
                if (!read(entry.z) || !std::isfinite(entry.z))
                    return false;
            }
        }
        return true;
    }

    bool readFaces(size_t vertexCount, std::vector<uint32_t>& output)
    {
        uint32_t count = 0;
        if (!read(count) || !count || count > 65535)
            return false;
        output.reserve(static_cast<size_t>(count) * 3);
        for (uint32_t face = 0; face < count; ++face) {
            uint32_t corners = 0;
            if (!read(corners) || corners < 3 || corners > 16)
                return false;
            std::array<uint32_t, 16> indices{};
            for (uint32_t corner = 0; corner < corners; ++corner) {
                if (!read(indices[corner]) || indices[corner] >= vertexCount)
                    return false;
            }
            for (uint32_t corner = 2; corner < corners; ++corner) {
                output.insert(output.end(), {indices[0], indices[corner - 1], indices[corner]});
            }
        }
        return true;
    }
};

}

bool readDirectXMesh(std::string_view text, DirectXMesh& result)
{
    DirectXMesh mesh;
    if (!XMeshReader(text).readMesh(mesh))
        return false;
    result = std::move(mesh);
    return true;
}
}
