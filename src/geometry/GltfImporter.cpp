#include "geometry/GltfImporter.h"

#include <tiny_gltf.h>

#include <cmath>
#include <cstring>
#include <unordered_map>

namespace engine
{
namespace
{
// glTF component / type / mode constants (the subset this importer uses).
constexpr int kComponentTypeUnsignedByte = 5121;
constexpr int kComponentTypeUnsignedShort = 5123;
constexpr int kComponentTypeUnsignedInt = 5125;
constexpr int kComponentTypeFloat = 5126;
constexpr int kTypeScalar = 1;
constexpr int kTypeVec2 = 2;
constexpr int kTypeVec3 = 3;
constexpr int kTypeVec4 = 4;
constexpr int kModeTriangles = 4;

int numComponentsForType(int type)
{
    switch (type)
    {
        case kTypeScalar:
            return 1;
        case kTypeVec2:
            return 2;
        case kTypeVec3:
            return 3;
        case kTypeVec4:
            return 4;
        default:
            return 0;
    }
}

/// @brief Returns a pointer to an accessor's data, or nullptr if invalid.
/// @param availableBytes Receives the number of readable bytes from that pointer.
const unsigned char* accessorData(const tinygltf::Model& model, const tinygltf::Accessor& accessor,
                                  std::size_t& availableBytes)
{
    availableBytes = 0;
    if (accessor.bufferView < 0 ||
        accessor.bufferView >= static_cast<int>(model.bufferViews.size()))
    {
        return nullptr;
    }

    const auto& view = model.bufferViews[accessor.bufferView];
    if (view.buffer < 0 || view.buffer >= static_cast<int>(model.buffers.size()))
    {
        return nullptr;
    }

    const auto& buffer = model.buffers[view.buffer];
    const std::size_t offset = view.byteOffset + accessor.byteOffset;
    if (offset > buffer.data.size())
    {
        return nullptr;
    }

    availableBytes = buffer.data.size() - offset;
    return buffer.data.data() + offset;
}

/// @brief Reads a float-component accessor (POSITION / NORMAL / TEXCOORD_0).
bool readFloatAccessor(const tinygltf::Model& model, const tinygltf::Accessor& accessor,
                       std::vector<float>& out)
{
    if (accessor.componentType != kComponentTypeFloat)
    {
        return false;
    }

    const int components = numComponentsForType(accessor.type);
    if (components <= 0)
    {
        return false;
    }

    const std::size_t valueCount = accessor.count * static_cast<std::size_t>(components);
    const std::size_t byteCount = valueCount * sizeof(float);

    std::size_t available = 0;
    const unsigned char* base = accessorData(model, accessor, available);
    if (base == nullptr || available < byteCount)
    {
        return false;
    }

    out.resize(valueCount);
    std::memcpy(out.data(), base, byteCount);
    return true;
}

/// @brief Reads an index accessor (unsigned byte/short/int), rebased by vertexOffset.
bool readIndexAccessor(const tinygltf::Model& model, const tinygltf::Accessor& accessor,
                       unsigned int vertexOffset, std::vector<unsigned int>& out)
{
    const int componentType = accessor.componentType;
    if (componentType != kComponentTypeUnsignedByte &&
        componentType != kComponentTypeUnsignedShort &&
        componentType != kComponentTypeUnsignedInt)
    {
        return false;
    }

    const std::size_t stride = componentType == kComponentTypeUnsignedByte
                                   ? 1u
                                   : (componentType == kComponentTypeUnsignedShort ? 2u : 4u);

    std::size_t available = 0;
    const unsigned char* base = accessorData(model, accessor, available);
    if (base == nullptr || available < accessor.count * stride)
    {
        return false;
    }

    out.reserve(accessor.count);
    for (std::size_t i = 0; i < accessor.count; ++i)
    {
        const unsigned char* element = base + i * stride;
        unsigned int index = 0;
        if (stride == 1)
        {
            index = element[0];
        }
        else
        {
            std::memcpy(&index, element, stride);
        }
        out.push_back(vertexOffset + index);
    }

    return true;
}

/// @brief Collects every node reachable from the scene roots (pre-order DFS).
///
/// glTF scenes list only root nodes; the meshes often live on descendants, so a
/// loader must walk the hierarchy rather than just the roots.
std::vector<int> collectNodeIndices(const tinygltf::Model& model, const std::vector<int>& roots)
{
    std::vector<int> ordered;
    std::vector<bool> visited(model.nodes.size(), false);
    std::vector<int> stack(roots.rbegin(), roots.rend());

    while (!stack.empty())
    {
        const int nodeIndex = stack.back();
        stack.pop_back();
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(model.nodes.size()) ||
            visited[nodeIndex])
        {
            continue;
        }

        visited[nodeIndex] = true;
        ordered.push_back(nodeIndex);
        for (const int child : model.nodes[nodeIndex].children)
        {
            stack.push_back(child);
        }
    }

    return ordered;
}

/// @brief Builds a node's local TRS matrix from its explicit matrix or T/R/S fields.
Mat4 nodeLocalMatrix(const tinygltf::Node& node)
{
    if (node.matrix.size() == 16)
    {
        Mat4 matrix;
        for (int i = 0; i < 16; ++i)
        {
            matrix.elements[i] = static_cast<float>(node.matrix[i]);
        }
        return matrix;
    }

    const Vec3 translation = node.translation.size() == 3
        ? Vec3{static_cast<float>(node.translation[0]), static_cast<float>(node.translation[1]),
               static_cast<float>(node.translation[2])}
        : Vec3{0.0f, 0.0f, 0.0f};
    const Vec3 scale = node.scale.size() == 3
        ? Vec3{static_cast<float>(node.scale[0]), static_cast<float>(node.scale[1]),
               static_cast<float>(node.scale[2])}
        : Vec3{1.0f, 1.0f, 1.0f};

    Mat4 rotation = Mat4::identity();
    if (node.rotation.size() == 4)
    {
        float x = static_cast<float>(node.rotation[0]);
        float y = static_cast<float>(node.rotation[1]);
        float z = static_cast<float>(node.rotation[2]);
        float w = static_cast<float>(node.rotation[3]);
        const float norm = std::sqrt(x * x + y * y + z * z + w * w);
        if (norm > 1.0e-8f)
        {
            x /= norm;
            y /= norm;
            z /= norm;
            w /= norm;
        }
        rotation.elements[0] = 1.0f - 2.0f * (y * y + z * z);
        rotation.elements[1] = 2.0f * (x * y + w * z);
        rotation.elements[2] = 2.0f * (x * z - w * y);
        rotation.elements[4] = 2.0f * (x * y - w * z);
        rotation.elements[5] = 1.0f - 2.0f * (x * x + z * z);
        rotation.elements[6] = 2.0f * (y * z + w * x);
        rotation.elements[8] = 2.0f * (x * z + w * y);
        rotation.elements[9] = 2.0f * (y * z - w * x);
        rotation.elements[10] = 1.0f - 2.0f * (x * x + y * y);
    }

    return makeTranslation(translation) * rotation * makeScale(scale);
}

/// @brief World matrices for every reachable node (pre-order guarantees parents first).
std::unordered_map<int, Mat4> computeWorldMatrices(const tinygltf::Model& model,
                                                   const std::vector<int>& nodeIndices)
{
    std::unordered_map<int, int> parentOf;
    for (const int nodeIndex : nodeIndices)
    {
        for (const int child : model.nodes[nodeIndex].children)
        {
            parentOf[child] = nodeIndex;
        }
    }

    std::unordered_map<int, Mat4> world;
    for (const int nodeIndex : nodeIndices)
    {
        const auto parentIt = parentOf.find(nodeIndex);
        const Mat4 parentMatrix =
            parentIt != parentOf.end() ? world.at(parentIt->second) : Mat4::identity();
        world[nodeIndex] = parentMatrix * nodeLocalMatrix(model.nodes[nodeIndex]);
    }
    return world;
}

/// @brief Transforms a position with a column-major world matrix.
Vec3 transformPosition(const Mat4& m, const Vec3& p)
{
    return Vec3{
        m.elements[0] * p.x + m.elements[4] * p.y + m.elements[8] * p.z + m.elements[12],
        m.elements[1] * p.x + m.elements[5] * p.y + m.elements[9] * p.z + m.elements[13],
        m.elements[2] * p.x + m.elements[6] * p.y + m.elements[10] * p.z + m.elements[14],
    };
}

/// @brief Transforms a normal with the inverse-transpose of the world matrix.
Vec3 transformNormal(const Mat4& m, const Vec3& n)
{
    const Mat4 inv = inverse(m);
    const Vec3 transformed{
        inv.elements[0] * n.x + inv.elements[4] * n.y + inv.elements[8] * n.z,
        inv.elements[1] * n.x + inv.elements[5] * n.y + inv.elements[9] * n.z,
        inv.elements[2] * n.x + inv.elements[6] * n.y + inv.elements[10] * n.z,
    };
    return normalize(transformed);
}

/// @brief Reads one material's decoded base-color texture, if it has one.
bool readMaterialBaseColorTexture(const tinygltf::Model& model, int materialIndex,
                                  std::vector<unsigned char>& outRgba, int& outWidth,
                                  int& outHeight)
{
    if (materialIndex < 0 || materialIndex >= static_cast<int>(model.materials.size()))
    {
        return false;
    }
    const auto& textureInfo =
        model.materials[materialIndex].pbrMetallicRoughness.baseColorTexture;
    if (textureInfo.index < 0 || textureInfo.index >= static_cast<int>(model.textures.size()))
    {
        return false;
    }
    const int imageIndex = model.textures[textureInfo.index].source;
    if (imageIndex < 0 || imageIndex >= static_cast<int>(model.images.size()))
    {
        return false;
    }
    const auto& image = model.images[imageIndex];
    const std::size_t expected = static_cast<std::size_t>(image.width) * image.height * 4u;
    if (image.width > 0 && image.height > 0 && image.image.size() == expected)
    {
        outWidth = image.width;
        outHeight = image.height;
        outRgba = image.image;
        return true;
    }
    return false;
}
} // namespace

GltfImportResult GltfImporter::loadGlb(const std::filesystem::path& path)
{
    GltfImportResult result;

    tinygltf::TinyGLTF loader;
    tinygltf::Model model;
    std::string err;
    std::string warn;

    if (!loader.LoadBinaryFromFile(&model, &err, &warn, path.string()))
    {
        result.error = "Failed to load .glb '" + path.string() + "': " + err;
        return result;
    }

    result.nodeCount = static_cast<int>(model.nodes.size());
    result.meshCount = static_cast<int>(model.meshes.size());
    result.materialCount = static_cast<int>(model.materials.size());

    if (model.scenes.empty())
    {
        result.error = "No scenes in .glb '" + path.string() + "'.";
        return result;
    }

    int sceneIndex = model.defaultScene >= 0 ? model.defaultScene : 0;
    if (sceneIndex >= static_cast<int>(model.scenes.size()))
    {
        sceneIndex = 0;
    }

    unsigned int vertexOffset = 0;
    bool gotBaseColor = false;

    // P2.5 slice 1: node transforms now flow two ways - the legacy merged geometry
    // stays in node-local space (the Duck path, unchanged), while `parts` carries
    // the same geometry baked into world space for per-part spawning.
    const std::vector<int> nodeIndices = collectNodeIndices(model, model.scenes[sceneIndex].nodes);
    const std::unordered_map<int, Mat4> worldMatrices = computeWorldMatrices(model, nodeIndices);
    for (int nodeIndex : nodeIndices)
    {
        const auto& node = model.nodes[nodeIndex];
        if (!node.name.empty())
        {
            GltfNodeInfo nodeInfo;
            nodeInfo.name = node.name;
            nodeInfo.worldMatrix = worldMatrices.at(nodeIndex);
            result.nodes.push_back(std::move(nodeInfo));
        }
        if (node.mesh < 0 || node.mesh >= static_cast<int>(model.meshes.size()))
        {
            continue;
        }

        const auto& mesh = model.meshes[node.mesh];
        for (const auto& primitive : mesh.primitives)
        {
            if (primitive.mode != kModeTriangles)
            {
                continue; // This spike imports triangle meshes only.
            }

            auto positionIt = primitive.attributes.find("POSITION");
            if (positionIt == primitive.attributes.end() || positionIt->second < 0 ||
                positionIt->second >= static_cast<int>(model.accessors.size()))
            {
                continue;
            }

            std::vector<float> positions;
            if (!readFloatAccessor(model, model.accessors[positionIt->second], positions))
            {
                continue;
            }

            const std::size_t vertexCount = positions.size() / 3;

            auto normalIt = primitive.attributes.find("NORMAL");
            const bool hasNormals = normalIt != primitive.attributes.end() &&
                                    normalIt->second >= 0 &&
                                    normalIt->second < static_cast<int>(model.accessors.size());
            std::vector<float> normals;
            if (hasNormals)
            {
                readFloatAccessor(model, model.accessors[normalIt->second], normals);
            }

            auto uvIt = primitive.attributes.find("TEXCOORD_0");
            const bool hasUv = uvIt != primitive.attributes.end() &&
                               uvIt->second >= 0 &&
                               uvIt->second < static_cast<int>(model.accessors.size());
            std::vector<float> uvs;
            if (hasUv)
            {
                readFloatAccessor(model, model.accessors[uvIt->second], uvs);
            }

            result.hasNormals = result.hasNormals || (hasNormals && normals.size() == vertexCount * 3);
            result.hasUv = result.hasUv || (hasUv && uvs.size() == vertexCount * 2);

            for (std::size_t i = 0; i < vertexCount; ++i)
            {
                Vertex vertex;
                vertex.position = Vec3{positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2]};
                if (hasNormals && normals.size() >= i * 3 + 3)
                {
                    vertex.normal = Vec3{normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]};
                }
                if (hasUv && uvs.size() >= i * 2 + 2)
                {
                    vertex.uv = Vec2{uvs[i * 2], uvs[i * 2 + 1]};
                }
                result.geometry.vertices.push_back(vertex);
            }

            const std::size_t indexStart = result.geometry.indices.size();
            if (primitive.indices >= 0 && primitive.indices < static_cast<int>(model.accessors.size()) &&
                readIndexAccessor(model, model.accessors[primitive.indices], vertexOffset,
                                  result.geometry.indices))
            {
                // Indexed path succeeded.
            }
            else
            {
                // Non-indexed primitive (or index read failure): dense index list.
                for (std::size_t i = 0; i < vertexCount; ++i)
                {
                    result.geometry.indices.push_back(vertexOffset + static_cast<unsigned int>(i));
                }
            }

            // P2.5: world-baked part with its own material (the legacy merge above
            // deliberately keeps node-local space for backward compatibility).
            const unsigned int partBase = vertexOffset;
            const bool normalsValid = hasNormals && normals.size() == vertexCount * 3;
            GltfPart part;
            part.name = node.name.empty() ? ("part" + std::to_string(nodeIndex)) : node.name;
            part.worldMatrix = worldMatrices.at(nodeIndex);
            part.geometry.vertices.reserve(vertexCount);
            for (std::size_t i = 0; i < vertexCount; ++i)
            {
                const Vertex& local = result.geometry.vertices[partBase + i];
                Vertex baked = local;
                baked.position = transformPosition(part.worldMatrix, local.position);
                if (normalsValid)
                {
                    baked.normal = transformNormal(part.worldMatrix, local.normal);
                }
                part.geometry.vertices.push_back(baked);
            }
            // A primitive's index count is triangles*3, NOT vertexCount - take exactly
            // the range this iteration appended.
            const std::size_t indexCount = result.geometry.indices.size() - indexStart;
            part.geometry.indices.reserve(indexCount);
            for (std::size_t i = 0; i < indexCount; ++i)
            {
                part.geometry.indices.push_back(
                    result.geometry.indices[indexStart + i] - partBase);
            }
            if (primitive.material >= 0 &&
                primitive.material < static_cast<int>(model.materials.size()))
            {
                const auto& gltfMaterial = model.materials[primitive.material];
                const auto& factor = gltfMaterial.pbrMetallicRoughness.baseColorFactor;
                if (factor.size() >= 4)
                {
                    part.baseColor = std::vector<float>{static_cast<float>(factor[0]),
                                                        static_cast<float>(factor[1]),
                                                        static_cast<float>(factor[2]),
                                                        static_cast<float>(factor[3])};
                }
                part.metallic = static_cast<float>(gltfMaterial.pbrMetallicRoughness.metallicFactor);
                part.roughness = static_cast<float>(gltfMaterial.pbrMetallicRoughness.roughnessFactor);
                if (gltfMaterial.emissiveFactor.size() == 3 &&
                    (gltfMaterial.emissiveFactor[0] > 0.0 || gltfMaterial.emissiveFactor[1] > 0.0 ||
                     gltfMaterial.emissiveFactor[2] > 0.0))
                {
                    part.emissive = Vec3{static_cast<float>(gltfMaterial.emissiveFactor[0]),
                                         static_cast<float>(gltfMaterial.emissiveFactor[1]),
                                         static_cast<float>(gltfMaterial.emissiveFactor[2])};
                }
                readMaterialBaseColorTexture(model, primitive.material,
                                             part.baseColorTextureRgba, part.baseColorTextureWidth,
                                             part.baseColorTextureHeight);
                part.hasBaseColorTexture = !part.baseColorTextureRgba.empty();
            }
            result.parts.push_back(std::move(part));

            vertexOffset += static_cast<unsigned int>(vertexCount);

            if (!gotBaseColor && primitive.material >= 0 &&
                primitive.material < static_cast<int>(model.materials.size()))
            {
                const auto& factor =
                    model.materials[primitive.material].pbrMetallicRoughness.baseColorFactor;
                if (factor.size() >= 4)
                {
                    result.baseColor[0] = static_cast<float>(factor[0]);
                    result.baseColor[1] = static_cast<float>(factor[1]);
                    result.baseColor[2] = static_cast<float>(factor[2]);
                    result.baseColor[3] = static_cast<float>(factor[3]);
                    gotBaseColor = true;
                }
            }
        }
    }

    // P2.5: punctual lights (KHR_lights_punctual) resolved to world space.
    for (int nodeIndex : nodeIndices)
    {
        const auto& node = model.nodes[nodeIndex];
        if (node.light < 0 || node.light >= static_cast<int>(model.lights.size()))
        {
            continue;
        }
        const auto& gltfLight = model.lights[node.light];
        GltfLight light;
        light.name = gltfLight.name.empty() ? ("light" + std::to_string(nodeIndex))
                                            : gltfLight.name;
        light.type = gltfLight.type == "directional" ? 1 : (gltfLight.type == "spot" ? 2 : 0);
        if (gltfLight.color.size() == 3)
        {
            light.color = Vec3{static_cast<float>(gltfLight.color[0]),
                               static_cast<float>(gltfLight.color[1]),
                               static_cast<float>(gltfLight.color[2])};
        }
        light.intensity = gltfLight.intensity;
        light.range = gltfLight.range;
        const Mat4& m = worldMatrices.at(nodeIndex);
        light.position = Vec3{m.elements[12], m.elements[13], m.elements[14]};
        light.direction = normalize(Vec3{-m.elements[8], -m.elements[9], -m.elements[10]});
        result.lights.push_back(std::move(light));
    }

    // Extract the first available base-color texture (RGBA decoded by tinygltf/stb).
    for (const auto& mesh : model.meshes)
    {
        for (const auto& primitive : mesh.primitives)
        {
            if (primitive.material < 0 ||
                primitive.material >= static_cast<int>(model.materials.size()))
            {
                continue;
            }
            const auto& textureInfo =
                model.materials[primitive.material].pbrMetallicRoughness.baseColorTexture;
            if (textureInfo.index < 0 ||
                textureInfo.index >= static_cast<int>(model.textures.size()))
            {
                continue;
            }
            const int imageIndex = model.textures[textureInfo.index].source;
            if (imageIndex < 0 || imageIndex >= static_cast<int>(model.images.size()))
            {
                continue;
            }
            const auto& image = model.images[imageIndex];
            const std::size_t expected =
                static_cast<std::size_t>(image.width) * image.height * 4u;
            if (image.width > 0 && image.height > 0 && image.image.size() == expected)
            {
                result.baseColorTextureWidth = image.width;
                result.baseColorTextureHeight = image.height;
                result.baseColorTextureRgba = image.image;
                result.hasBaseColorTexture = true;
            }
            break;
        }
        if (result.hasBaseColorTexture)
        {
            break;
        }
    }

    result.ok = !result.geometry.vertices.empty();
    if (!result.ok)
    {
        result.error = "No triangle geometry found in .glb '" + path.string() + "'.";
    }

    return result;
}
} // namespace engine