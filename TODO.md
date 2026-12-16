# TODO

## Completed

- [x] Refactor RuntimeFactory from switch-case to registration pattern
- [x] Create public API headers (engine.hpp, runtime.hpp, renderer.hpp, ecs.hpp, assets.hpp)
- [x] Split project into engine library and atmospheric_demo example
- [x] Update README for engine library documentation
- [x] Remove redundant engine_source_layout_exists test
- [x] Create comprehensive library documentation
- [x] Add Dear ImGui as a pinned git submodule and restore Git LFS assets
- [x] Linux support: X11 GLFW build, stb_image texture decoding, software overlay painter for
      menu/settings/loading/VN screens (Windows WIC/GDI paths preserved)
- [x] Pull engine updates from color-fps: glTF/GLB importer (tinygltf, parts, lights,
      base-color textures), textured world materials, shader sun-intensity fix,
      `Shader::setVec4`, jump-landing grounding fix, marker-ball eye-height defaults
- [x] Add GltfImporterTests (Duck.glb + synthetic transform/light GLB)

## Known Limitations

### Debug Build Requires ImGui

- Debug builds need the `external/imgui` submodule (`git submodule update --init --recursive`)
- Release builds work without it (debug UI is compiled out)

### glTF Import Limitations

- Supports `.gltf`/`.glb` geometry, node transforms, KHR_lights_punctual, parts, and first
  base-color texture
- No skeletal animation, morph targets, or full material graph/extension coverage yet
- Windows GLFW is built X11-only; Linux runs through X11/XWayland

## Next Steps

### Priority: Medium

- [x] Add unit tests for math utilities (vector/matrix operations)
- [ ] Add unit tests for ECS system behavior
- [x] Add unit tests for asset manager functionality (smoke round-trip)
- [ ] Add movement/controller regression tests (port from color-fps)

### Priority: Low

- [x] Implement glTF/GLB model parsing
- [x] Add Doxygen-style comments to public headers
- [ ] Consider adding more example applications

## Current State

### Build Status

- ✅ Release build working on Linux (Ninja + GCC)
- ✅ Debug build working on Linux with the ImGui submodule
- ✅ All 59 tests passing (6 smoke + 34 math + 16 obj + 3 gltf)
- ✅ Wavefront OBJ parsing with fan triangulation, normals, UVs, negative indices
- ✅ glTF/GLB importer with parts, lights, transforms, and base-color texture decoding
- ✅ atmospheric_demo runs on Linux (Mesa Intel OpenGL, menu overlay/audio startup verified)
- Windows presets and `_WIN32` code paths preserved; not re-tested on Windows here

### Project Structure

```
engine-lib/
├── include/engine/          # Public API headers
├── src/                     # Engine implementation
├── examples/atmospheric_demo/  # Example application
├── tests/                   # Unit tests
└── docs/                    # Documentation
    ├── architecture.md      # System architecture overview
    ├── installation.md      # Installation guide
    ├── quickstart/          # Getting started guide
    ├── runtime/             # Runtime system documentation
    ├── renderer/            # Renderer documentation
    ├── ecs/                  # ECS documentation
    ├── assets/               # Asset management documentation
    └── examples/             # Example walkthroughs
```
