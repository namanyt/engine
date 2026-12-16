#pragma once

#include "geometry/Geometry.h"

#include <filesystem>
#include <string>
#include <vector>

namespace engine
{
/// @brief One punctual light (KHR_lights_punctual) resolved to world space.
struct GltfLight final
{
    std::string name;
    int type = 0;                  ///< 0 = point, 1 = directional, 2 = spot.
    Vec3 color{1.0f, 1.0f, 1.0f};
    double intensity = 1.0;        ///< glTF units: candela (point/spot), lux (directional).
    double range = 0.0;            ///< 0 = infinite (glTF convention).
    Vec3 position{};               ///< World space (node transform applied).
    Vec3 direction{};              ///< World-space travel direction (directional/spot).
};

/// @brief One mesh part with its geometry baked into world space.
///
/// The legacy merged @ref GltfImportResult::geometry stays in node-local space for
/// backward compatibility; new consumers (P2.5) spawn parts from this list instead,
/// which carries per-part materials and the applied node transforms.
struct GltfPart final
{
    std::string name;
    Geometry geometry;                       ///< Positions/normals transformed to world space.
    Mat4 worldMatrix{Mat4::identity()};      ///< Node world matrix (inspection/testing).
    std::vector<float> baseColor{1.0f, 1.0f, 1.0f, 1.0f}; ///< This part's baseColorFactor.
    float metallic = 0.0f;    ///< pbrMetallicRoughness.metallicFactor.
    float roughness = 0.85f;  ///< pbrMetallicRoughness.roughnessFactor.
    Vec3 emissive{};          ///< emissiveFactor (zero = no emission).
    bool hasBaseColorTexture = false;
    std::vector<unsigned char> baseColorTextureRgba;
    int baseColorTextureWidth = 0;
    int baseColorTextureHeight = 0;
};

/// @brief A named glTF node with its world transform (empty nodes included -
/// empties are how artists place anchor points like a weapon muzzle).
struct GltfNodeInfo final
{
    std::string name;
    Mat4 worldMatrix{Mat4::identity()};

    Vec3 translation() const
    {
        // Column-major storage: the translation column is 12..14.
        return Vec3{worldMatrix.elements[12], worldMatrix.elements[13],
                    worldMatrix.elements[14]};
    }
};

/// @brief Result of importing a binary glTF (.glb) file.
///
/// Geometry is merged across all triangle primitives in the file's root scene.
/// Metadata (counts, feature flags, first base color) is exposed so callers and
/// tests can validate an import without a GL context.
struct GltfImportResult final
{
    Geometry geometry;                          ///< Merged vertices + indices.
    int nodeCount = 0;                          ///< glTF node count.
    int meshCount = 0;                          ///< glTF mesh count.
    int materialCount = 0;                      ///< glTF material count.
    bool hasNormals = false;                    ///< At least one primitive had NORMAL.
    bool hasUv = false;                         ///< At least one primitive had TEXCOORD_0.
    std::vector<float> baseColor{1.0f, 1.0f, 1.0f, 1.0f}; ///< First material baseColorFactor (RGBA).
    std::vector<unsigned char> baseColorTextureRgba; ///< Decoded base-color texture (RGBA8), if any.
    int baseColorTextureWidth = 0;                   ///< Base-color texture width (px).
    int baseColorTextureHeight = 0;                  ///< Base-color texture height (px).
    bool hasBaseColorTexture = false;                ///< True when a base-color texture was decoded.
    bool ok = false;                            ///< True when geometry was produced.
    std::string error;                          ///< Error message when !ok.

    std::vector<GltfPart> parts;                ///< Per-node parts, world-baked (P2.5).
    std::vector<GltfLight> lights;              ///< Punctual lights, world-resolved (P2.5).
    std::vector<GltfNodeInfo> nodes;            ///< All named nodes + world transforms.
};

/// @brief glTF/GLB model importer (wraps the vendored tinygltf loader).
///
/// Mirrors ObjParser: a small CPU-side entry point that turns a file into an
/// engine @ref Geometry. Mesh-to-GPU upload, materials, textures, hierarchy and
/// lights are layered on top in the full import work (see TODO.md P2.5).
class GltfImporter
{
  public:
    /// @brief Loads a binary glTF file and merges its triangle geometry.
    /// @param path Path to the .glb file.
    /// @return Import result; inspect @c ok and @c error.
    static GltfImportResult loadGlb(const std::filesystem::path& path);
};
} // namespace engine