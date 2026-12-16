#include "geometry/GltfImporter.h"

#include <cmath>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
std::filesystem::path duckPath()
{
    return std::filesystem::path(ENGINE_SOURCE_DIR) / "assets" / "models" / "Duck.glb";
}

// Loads the Khronos sample Duck and validates the CPU-side import (no GL context).
int gltf_duck_loads()
{
    const auto path = duckPath();
    if (!std::filesystem::exists(path))
    {
        std::cerr << "Duck.glb not found at " << path.string() << "\n";
        return 1;
    }

    const engine::GltfImportResult result = engine::GltfImporter::loadGlb(path);
    if (!result.ok)
    {
        std::cerr << "Import failed: " << result.error << "\n";
        return 1;
    }

    if (result.geometry.vertices.empty() || result.geometry.indices.empty())
    {
        std::cerr << "Expected non-empty geometry.\n";
        return 1;
    }

    // Every index must reference a valid vertex.
    for (unsigned int index : result.geometry.indices)
    {
        if (index >= result.geometry.vertices.size())
        {
            std::cerr << "Index out of range: " << index << " of "
                      << result.geometry.vertices.size() << "\n";
            return 1;
        }
    }

    if (!result.hasNormals)
    {
        std::cerr << "Expected the Duck to carry normals.\n";
        return 1;
    }

    if (!result.hasUv)
    {
        std::cerr << "Expected the Duck to carry UVs.\n";
        return 1;
    }

    if (result.meshCount < 1 || result.materialCount < 1)
    {
        std::cerr << "Expected at least 1 mesh and 1 material, got " << result.meshCount
                  << " / " << result.materialCount << "\n";
        return 1;
    }

    if (!result.hasBaseColorTexture || result.baseColorTextureRgba.empty())
    {
        std::cerr << "Expected the Duck to carry a decoded base-color texture.\n";
        return 1;
    }

    std::cout << "Duck imported: " << result.geometry.vertices.size() << " vertices, "
              << result.geometry.indices.size() << " indices, " << result.meshCount << " mesh(es), "
              << result.materialCount << " material(s), baseColorTexture="
              << result.baseColorTextureWidth << "x" << result.baseColorTextureHeight << "."
              << "\n";
    return 0;
}

// Writes a minimal hand-crafted GLB: one triangle at the origin owned by a node
// translated to (2,3,4), plus a second node carrying a KHR_lights_punctual point
// light at (10,20,30). Used to lock the P2.5 transform + light import behavior.
bool writeTransformLightGlb(const std::filesystem::path& outPath)
{
    // Nodes: 0 = triangle (dense indices), 1 = indexed quad (6 indices for 4 verts -
    // this is what catches index-range bugs), 2 = point light node.
    const std::string json = R"JSON({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1, 2]}],
        "nodes": [
            {"name": "Tri", "translation": [2, 3, 4], "mesh": 0},
            {"name": "Quad", "translation": [5, 0, 0], "mesh": 1},
            {"name": "Lamp", "translation": [10, 20, 30],
             "extensions": {"KHR_lights_punctual": {"light": 0}}}
        ],
        "meshes": [
            {"primitives": [{"attributes": {"POSITION": 0}, "mode": 4}]},
            {"primitives": [{"attributes": {"POSITION": 2}, "indices": 1, "mode": 4}]}
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
             "min": [0, 0, 0], "max": [1, 1, 0]},
            {"bufferView": 1, "componentType": 5123, "count": 6, "type": "SCALAR"},
            {"bufferView": 2, "componentType": 5126, "count": 4, "type": "VEC3",
             "min": [0, 0, 0], "max": [1, 1, 0]}
        ],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962},
            {"buffer": 0, "byteOffset": 36, "byteLength": 12, "target": 34963},
            {"buffer": 0, "byteOffset": 48, "byteLength": 48, "target": 34962}
        ],
        "buffers": [{"byteLength": 96}],
        "extensionsUsed": ["KHR_lights_punctual"],
        "extensions": {"KHR_lights_punctual": {"lights": [
            {"color": [1, 0.8, 0.5], "intensity": 79.6, "type": "point"}
        ]}}
    })JSON";

    std::vector<std::uint8_t> bin(96, 0);
    auto putFloat = [&bin](std::size_t offset, float value) {
        std::memcpy(bin.data() + offset, &value, 4);
    };
    auto putU16 = [&bin](std::size_t offset, std::uint16_t value) {
        std::memcpy(bin.data() + offset, &value, 2);
    };
    // Triangle (0,0,0) (1,0,0) (0,1,0)
    const float tri[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    for (int i = 0; i < 9; ++i)
    {
        putFloat(static_cast<std::size_t>(i) * 4, tri[i]);
    }
    // Quad indices 0,1,2 0,2,3
    const std::uint16_t quadIndices[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i)
    {
        putU16(36 + static_cast<std::size_t>(i) * 2, quadIndices[i]);
    }
    // Quad (0,0,0) (1,0,0) (1,1,0) (0,1,0)
    const float quad[12] = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
    for (int i = 0; i < 12; ++i)
    {
        putFloat(48 + static_cast<std::size_t>(i) * 4, quad[i]);
    }

    auto pad4 = [](std::size_t size) -> std::size_t { return (size + 3) / 4 * 4; };
    const std::size_t jsonLen = pad4(json.size());
    const std::uint32_t total = 12 + 8 + static_cast<std::uint32_t>(jsonLen) + 8 + 96;

    std::ofstream file(outPath, std::ios::binary);
    if (!file)
    {
        return false;
    }
    const std::uint32_t magic = 0x46546C67; // "glTF"
    const std::uint32_t version = 2;
    file.write(reinterpret_cast<const char*>(&magic), 4);
    file.write(reinterpret_cast<const char*>(&version), 4);
    file.write(reinterpret_cast<const char*>(&total), 4);

    const std::uint32_t jsonChunkLen = static_cast<std::uint32_t>(jsonLen);
    const std::uint32_t jsonChunkType = 0x4E4F534A; // "JSON"
    file.write(reinterpret_cast<const char*>(&jsonChunkLen), 4);
    file.write(reinterpret_cast<const char*>(&jsonChunkType), 4);
    file.write(json.data(), static_cast<std::streamsize>(json.size()));
    for (std::size_t i = json.size(); i < jsonLen; ++i)
    {
        file.put(' ');
    }

    const std::uint32_t binChunkLen = 96;
    const std::uint32_t binChunkType = 0x004E4942; // "BIN\0"
    file.write(reinterpret_cast<const char*>(&binChunkLen), 4);
    file.write(reinterpret_cast<const char*>(&binChunkType), 4);
    file.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
    return static_cast<bool>(file);
}

bool closeEnough(float value, float expected, float tolerance = 1.0e-3f)
{
    return std::fabs(value - expected) <= tolerance;
}

// Node translations must land in part geometry (world-baked), per-part index
// ranges must stay intact (indexed quad), and the punctual light must come out
// world-resolved with its glTF color/intensity intact.
int gltf_node_transform_and_light_import()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "engine_gltf_transform_light_test.glb";
    if (!writeTransformLightGlb(path))
    {
        std::cerr << "Failed to write test .glb fixture.\n";
        return 1;
    }

    const engine::GltfImportResult result = engine::GltfImporter::loadGlb(path);
    std::filesystem::remove(path);
    if (!result.ok)
    {
        std::cerr << "Import failed: " << result.error << "\n";
        return 1;
    }

    if (result.parts.size() != 2)
    {
        std::cerr << "Expected exactly 2 parts, got " << result.parts.size() << "\n";
        return 1;
    }

    // Part 0: the triangle, dense indices, baked by translation (2,3,4).
    const auto& tri = result.parts[0];
    if (tri.geometry.vertices.size() != 3 || tri.geometry.indices.size() != 3)
    {
        std::cerr << "Triangle part: " << tri.geometry.vertices.size() << " verts, "
                  << tri.geometry.indices.size() << " indices (want 3/3).\n";
        return 1;
    }
    const float triExpected[9] = {2, 3, 4, 3, 3, 4, 2, 4, 4};
    for (int i = 0; i < 3; ++i)
    {
        const auto& vertex = tri.geometry.vertices[i];
        if (!closeEnough(vertex.position.x, triExpected[i * 3]) ||
            !closeEnough(vertex.position.y, triExpected[i * 3 + 1]) ||
            !closeEnough(vertex.position.z, triExpected[i * 3 + 2]))
        {
            std::cerr << "Triangle baked vertex " << i << " wrong.\n";
            return 1;
        }
    }

    // Part 1: the indexed quad, baked by translation (5,0,0). Its 6 indices must
    // survive the rebase to [0,1,2,0,2,3] - a vertexCount-based index range
    // produces 4 garbage entries here.
    const auto& quad = result.parts[1];
    if (quad.geometry.vertices.size() != 4 || quad.geometry.indices.size() != 6)
    {
        std::cerr << "Quad part: " << quad.geometry.vertices.size() << " verts, "
                  << quad.geometry.indices.size() << " indices (want 4/6).\n";
        return 1;
    }
    const float quadExpected[12] = {5, 0, 0, 6, 0, 0, 6, 1, 0, 5, 1, 0};
    for (int i = 0; i < 4; ++i)
    {
        const auto& vertex = quad.geometry.vertices[i];
        if (!closeEnough(vertex.position.x, quadExpected[i * 3]) ||
            !closeEnough(vertex.position.y, quadExpected[i * 3 + 1]) ||
            !closeEnough(vertex.position.z, quadExpected[i * 3 + 2]))
        {
            std::cerr << "Quad baked vertex " << i << " wrong.\n";
            return 1;
        }
    }
    const unsigned int quadIndexExpected[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i)
    {
        if (quad.geometry.indices[i] != quadIndexExpected[i])
        {
            std::cerr << "Quad index " << i << " = " << quad.geometry.indices[i]
                      << ", want " << quadIndexExpected[i] << ".\n";
            return 1;
        }
    }

    if (result.lights.size() != 1)
    {
        std::cerr << "Expected exactly 1 light, got " << result.lights.size() << "\n";
        return 1;
    }
    const auto& light = result.lights[0];
    if (light.type != 0)
    {
        std::cerr << "Expected point light type 0, got " << light.type << "\n";
        return 1;
    }
    if (!closeEnough(light.position.x, 10.0f) || !closeEnough(light.position.y, 20.0f) ||
        !closeEnough(light.position.z, 30.0f))
    {
        std::cerr << "Light at (" << light.position.x << ", " << light.position.y << ", "
                  << light.position.z << "), expected (10, 20, 30)\n";
        return 1;
    }
    if (!closeEnough(static_cast<float>(light.intensity), 79.6f, 0.01f))
    {
        std::cerr << "Light intensity " << light.intensity << ", expected 79.6\n";
        return 1;
    }
    if (!closeEnough(light.color.y, 0.8f, 0.01f) || !closeEnough(light.color.z, 0.5f, 0.01f))
    {
        std::cerr << "Light color wrong.\n";
        return 1;
    }

    std::cout << "Transform + index-range + light import verified: triangle baked to "
              << "(2,3,4)+, quad indices [0,1,2,0,2,3] intact, point light at (10,20,30) "
              << "@ 79.6 cd.\n";
    return 0;
}
// A missing file must fail cleanly with a non-empty error, not crash.
int gltf_missing_file_reports_error()
{
    const engine::GltfImportResult result =
        engine::GltfImporter::loadGlb(std::filesystem::path("/nonexistent/definitely_missing.glb"));

    if (result.ok)
    {
        std::cerr << "Expected import of a missing file to fail.\n";
        return 1;
    }

    if (result.error.empty())
    {
        std::cerr << "Expected a non-empty error message.\n";
        return 1;
    }

    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    const std::vector<std::pair<std::string_view, int (*)()>> tests = {
        {"gltf_duck_loads", &gltf_duck_loads},
        {"gltf_node_transform_and_light_import", &gltf_node_transform_and_light_import},
        {"gltf_missing_file_reports_error", &gltf_missing_file_reports_error},
    };

    if (argc != 2)
    {
        std::cerr << "Usage: GltfImporterTests <test-name>\n";
        return 1;
    }

    const std::string_view requestedTest = argv[1];
    for (const auto& [name, function] : tests)
    {
        if (name == requestedTest)
        {
            return function();
        }
    }

    std::cerr << "Unknown test: " << requestedTest << "\n";
    return 1;
}