#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <vector>

namespace pzre::actorShaders {
struct ShaderFile {
    const wchar_t* filename;
    size_t bytes;
    uint64_t fingerprint;
};

constexpr ShaderFile vertexFile{L"town.entry.zombie_vs.spv", 28236, 0x9ffb3cc185825867ull};
constexpr ShaderFile fragmentFile{L"town.entry.zombie_fs.spv", 52188, 0xa8266d455eef8945ull};
constexpr ShaderFile depthFile{L"town.entry.zombie_depth_fs.spv", 21664, 0xb52920c361241438ull};
constexpr ShaderFile shadowVertexFile{L"town.entry.zombie_shadow_vs.spv", 12436, 0x42e52a733717c236ull};
constexpr ShaderFile shadowFragmentFile{L"town.entry.zombie_shadow_fs.spv", 6536, 0xa4a42f27d449e5ceull};
constexpr ShaderFile vehicleVertexFile{L"town.entry.vehicle_vs.spv", 6984, 0x9e5424bb50e59a32ull};
constexpr ShaderFile vehicleFragmentFile{L"town.entry.vehicle_fs.spv", 19228, 0x933f3e4e47f03809ull};
constexpr ShaderFile heldVertexFile{L"town.entry.town_body_vs.spv", 10716, 0xbae6d4d1a3798e77ull};
constexpr ShaderFile heldFragmentFile{L"town.entry.town_body_fs.spv", 12928, 0x1a67b7c1f5039741ull};

inline std::vector<uint32_t> readModule(const std::filesystem::path& directory, const ShaderFile& source)
{
    std::ifstream file(directory / source.filename, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() != static_cast<std::streamoff>(source.bytes))
        return {};
    std::vector<uint32_t> words(source.bytes / sizeof(uint32_t));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(words.data()), static_cast<std::streamsize>(source.bytes)) ||
        words[0] != 0x07230203)
        return {};
    auto hash = uint64_t{0xcbf29ce484222325ull};
    const auto* bytes = reinterpret_cast<const unsigned char*>(words.data());
    for (size_t i = 0; i < source.bytes; ++i)
        hash = (hash ^ bytes[i]) * 0x100000001b3ull;
    return hash == source.fingerprint ? words : std::vector<uint32_t>{};
}

struct ProjectionIds {
    uint32_t pushType;
    uint32_t pushVariable;
    uint32_t vec4;
    uint32_t gpuVec4Array;
    uint32_t physicalVec4;
    std::array<uint32_t, 6> offsets;
    uint32_t position;
    uint32_t originalValue;
    uint32_t instanceIndex;
    std::array<uint32_t, 3> world;
    std::array<uint32_t, 8> rasterBias;
    uint32_t viewVectorType = 0;
    uint32_t viewVectorOutput = 0;
    bool anchoredDepth = false;
};

// These IDs are from the fingerprinted modules above. The original vertex
// shader computes a posed world position before converting it to its iso view.
constexpr ProjectionIds bodyProjection{121, 123, 75, 88, 402, {152, 526, 707, 107, 113, 98},
    1561, 3914, 1616, {3320, 3332, 3340}, {3592, 8169, 3652, 8172, 3851, 3910, 3786, 8174}};
constexpr ProjectionIds shadowProjection{111, 113, 74, 87, 0, {191, 431, 888, 106, 881, 97},
    729, 1437, 747, {941, 943, 938}, {}};
// The vehicle's instance index comes from its physical-address draw packet.
constexpr ProjectionIds vehicleProjection{100, 102, 84, 0, 0, {163, 151, 0, 0, 95, 87},
    134, 520, 185, {298, 303, 308}, {}, 76, 140};
constexpr ProjectionIds heldProjection{112, 114, 75, 90, 1463, {157, 225, 2472, 2473, 94, 0},
    511, 2352, 2476, {996, 999, 1002}, {}, 0, 0, true};

enum SpirvOp : uint32_t {
    TypeRuntimeArray = 29, TypeStruct = 30, TypePointer = 32, Constant = 43, Function = 54, Load = 61, Store = 62,
    AccessChain = 65, Decorate = 71, MemberDecorate = 72, CompositeConstruct = 80, CompositeExtract = 81,
    CompositeInsert = 82,
    IAdd = 128, FAdd = 129, FSub = 131, FMul = 133, FDiv = 136, VectorTimesScalar = 142,
};

inline void emit(std::vector<uint32_t>& output, SpirvOp op, std::initializer_list<uint32_t> operands)
{
    output.push_back((static_cast<uint32_t>(operands.size() + 1u) << 16) | op);
    output.insert(output.end(), operands.begin(), operands.end());
}

inline std::vector<uint32_t> withPerspective(const std::vector<uint32_t>& input, const ProjectionIds& abi)
{
    constexpr uint32_t floatType = 1;
    constexpr uint32_t uintType = 63;
    constexpr uint32_t pushConstant = 9;
    constexpr uint32_t physicalStorage = 5349;
    constexpr uint32_t offset = 35;
    constexpr uint32_t block = 2;
    constexpr uint32_t arrayStride = 6;
    constexpr uint32_t aligned = 2;
    if (input.size() < 6)
        return {};

    std::vector<uint32_t> output(input.begin(), input.begin() + 5);
    output.reserve(input.size() + 240);
    uint32_t next = input[3];
    const uint32_t cameraPointer = next++;
    const uint32_t vectorPointer = abi.physicalVec4 ? abi.physicalVec4 : next++;
    const bool newCameraTable = !abi.gpuVec4Array;
    const uint32_t cameraRows = newCameraTable ? next++ : 0;
    const uint32_t cameraTable = newCameraTable ? next++ : 0;
    const uint32_t cameraType = newCameraTable ? next++ : abi.gpuVec4Array;
    auto offsets = abi.offsets;
    bool decoration = false;
    bool pushType = false;
    bool declarations = false;
    bool positionStore = false;
    bool viewVectorStore = false;
    uint32_t viewVector = 0;
    auto expression = [&](SpirvOp op, uint32_t type, uint32_t lhs, uint32_t rhs) {
        const auto result = next++;
        emit(output, op, {type, result, lhs, rhs});
        return result;
    };
    for (size_t i = 5; i < input.size();) {
        const uint32_t size = input[i] >> 16;
        const uint32_t op = input[i] & 0xffffu;
        if (!size || size > input.size() - i)
            return {};
        const auto* source = input.data() + i;
        if (op == MemberDecorate && size == 5 && source[1] == abi.pushType && source[2] == 0 &&
            source[3] == offset && source[4] == 8) {
            if (newCameraTable) {
                emit(output, Decorate, {cameraRows, arrayStride, 16});
                emit(output, Decorate, {cameraTable, block});
                emit(output, MemberDecorate, {cameraTable, 0, offset, 0});
            }
            emit(output, MemberDecorate, {abi.pushType, 1, offset, 24});
            decoration = true;
        }
        if (op == TypeStruct && size == 3 && source[1] == abi.pushType) {
            if (newCameraTable) {
                emit(output, TypeRuntimeArray, {cameraRows, abi.vec4});
                emit(output, TypeStruct, {cameraTable, cameraRows});
                emit(output, TypePointer, {cameraType, physicalStorage, cameraTable});
            }
            emit(output, TypeStruct, {abi.pushType, source[2], cameraType});
            pushType = true;
        } else {
            if (op == Function && !declarations) {
                for (size_t index = 0; index < offsets.size(); ++index) {
                    if (!offsets[index]) {
                        offsets[index] = next++;
                        emit(output, Constant, {uintType, offsets[index], static_cast<uint32_t>(index)});
                    }
                }
                emit(output, TypePointer, {cameraPointer, pushConstant, cameraType});
                if (!abi.physicalVec4)
                    emit(output, TypePointer, {vectorPointer, physicalStorage, abi.vec4});
                declarations = true;
            }
            if (op == Store && size == 3 && source[1] == abi.position && source[2] == abi.originalValue) {
                const auto cameraSlot = next++;
                emit(output, AccessChain, {cameraPointer, cameraSlot, abi.pushVariable, offsets[1]});
                const auto camera = next++;
                emit(output, Load, {cameraType, camera, cameraSlot});
                auto cameraVector = [&](uint32_t index) {
                    const auto address = next++;
                    emit(output, AccessChain, {vectorPointer, address, camera, offsets[0], index});
                    const auto value = next++;
                    emit(output, Load, {abi.vec4, value, address, aligned, 16});
                    return value;
                };
                const auto columnX = cameraVector(offsets[0]);
                const auto columnY = cameraVector(offsets[1]);
                const auto columnZ = cameraVector(offsets[2]);
                const auto origin = cameraVector(offsets[3]);
                const auto eye = cameraVector(offsets[4]);
                const auto heightIndex = expression(IAdd, uintType, abi.instanceIndex, offsets[5]);
                const auto relief = cameraVector(heightIndex);
                const auto worldHeight = expression(FAdd, floatType,
                    expression(FMul, floatType, abi.world[2], expression(CompositeExtract, floatType, eye, 3)),
                    expression(CompositeExtract, floatType, relief, 0));
                const auto x = expression(FSub, floatType, abi.world[0], expression(CompositeExtract, floatType, eye, 0));
                const auto y = expression(FSub, floatType, worldHeight, expression(CompositeExtract, floatType, eye, 1));
                const auto z = expression(FSub, floatType, abi.world[1], expression(CompositeExtract, floatType, eye, 2));
                if (abi.viewVectorOutput) {
                    viewVector = next++;
                    emit(output, CompositeConstruct, {abi.viewVectorType, viewVector, x, y, z});
                }
                const auto px = expression(VectorTimesScalar, abi.vec4, columnX, x);
                const auto py = expression(VectorTimesScalar, abi.vec4, columnY, y);
                const auto pz = expression(VectorTimesScalar, abi.vec4, columnZ, z);
                const auto xy = expression(FAdd, abi.vec4, px, py);
                const auto xyz = expression(FAdd, abi.vec4, xy, pz);
                auto clip = expression(FAdd, abi.vec4, xyz, origin);
                if (abi.anchoredDepth) {
                    const auto clipW = expression(CompositeExtract, floatType, clip, 3);
                    const auto depth = expression(CompositeExtract, floatType, clip, 2);
                    const auto anchor = expression(FMul, floatType, clipW,
                        expression(CompositeExtract, floatType, relief, 1));
                    const auto correction = expression(FMul, floatType,
                        expression(FSub, floatType, anchor, depth),
                        expression(CompositeExtract, floatType, relief, 2));
                    const auto corrected = expression(FAdd, floatType, depth, correction);
                    const auto anchored = next++;
                    emit(output, CompositeInsert, {abi.vec4, anchored, corrected, clip, 2});
                    clip = anchored;
                }
                if (abi.rasterBias[0]) {
                    // Retain the original mask dilation and depth-prepass bias in clip space.
                    const auto& native = abi.rasterBias;
                    const auto dx = expression(FDiv, floatType,
                        expression(FMul, floatType, 978, expression(FSub, floatType, native[1], native[0])), native[4]);
                    const auto dy = expression(FDiv, floatType,
                        expression(FMul, floatType, 978, expression(FSub, floatType, native[3], native[2])), native[5]);
                    const auto dz = expression(FSub, floatType, native[7], native[6]);
                    const auto bias = next++;
                    emit(output, CompositeConstruct, {abi.vec4, bias, dx, dy, dz, 145});
                    const auto w = expression(CompositeExtract, floatType, clip, 3);
                    clip = expression(FAdd, abi.vec4, clip, expression(VectorTimesScalar, abi.vec4, bias, w));
                }
                emit(output, Store, {abi.position, clip});
                positionStore = true;
            } else if (op == Store && size == 3 && viewVector && source[1] == abi.viewVectorOutput) {
                emit(output, Store, {abi.viewVectorOutput, viewVector});
                viewVectorStore = true;
            } else {
                output.insert(output.end(), source, source + size);
            }
        }
        i += size;
    }
    if (!decoration || !pushType || !declarations || !positionStore ||
        (abi.viewVectorOutput && !viewVectorStore))
        return {};
    output[3] = next;
    return output;
}
}
