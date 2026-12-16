# Engine Library

A C++ game engine library for atmospheric exploration projects.

## Overview

Engine is a custom C++ runtime and rendering framework designed for creating atmospheric, exploration-focused games. The engine provides a modular architecture with clear separation between core systems and application code.

## Features

- **OpenGL 3.3 Core Renderer** - Modern graphics pipeline with VAOs and shaders
- **Runtime Architecture** - Scene and mode management via registration API
- **Atmospheric Rendering** - Volumetric fog, HDR post-processing, bloom effects
- **Entity-Component System** - ECS-driven world systems for game objects
- **Asset Management** - Runtime asset loading with lazy shader compilation
- **3D Model Import** - Wavefront OBJ parser and glTF/GLB importer (normals, UVs, base-color textures, parts, lights)
- **Cross-Platform** - Windows (MSVC/MinGW) and Linux (X11/XWayland) builds
- **Scene Transitions** - Seamless runtime scene transitions with loading previews
- **Debug Tools** - ImGui-based debug UI and profiling tools (debug builds)
- **Procedural Generation** - Environment generation and primitive geometry

## Architecture

```
engine/
├── include/engine/          # Public API headers
│   ├── engine.hpp           # Main entry point
│   ├── runtime.hpp          # Runtime factory and modes
│   ├── renderer.hpp         # OpenGL rendering pipeline
│   ├── ecs.hpp               # Entity-component-system
│   └── assets.hpp            # Asset management
├── src/                     # Engine library source
│   ├── core/                 # Application, logging
│   ├── renderer/             # Rendering pipeline
│   ├── ecs/                  # ECS implementation
│   ├── assets/               # Asset management
│   ├── geometry/             # Geometry operations
│   ├── graphics/             # GPU wrappers (Mesh, buffers)
│   ├── math/                 # Vector/matrix types
│   └── primitives/           # Shape generators
├── examples/atmospheric_demo/  # Comprehensive demo application
├── tests/                   # Unit tests
└── external/                # Third-party dependencies (imgui is a submodule)
```

## Build Requirements

- C++17 compliant compiler (GCC 13+, Clang, MSVC 2022+)
- CMake 3.23+
- Ninja build system (recommended)
- OpenGL development libraries
- On Linux: X11 development libraries (GLFW is built with X11 support; it also runs under XWayland)
- GLFW 3 (vendored in `external/glfw`)
- GLAD (vendored in `external/glad`)
- Dear ImGui (git submodule at `external/imgui`)
- tinygltf and stb headers (vendored in `external/tinygltf` and `external/stb`)

### First-Time Setup

After cloning, initialize the dependencies and fetch LFS assets:

```bash
git submodule update --init --recursive
git lfs install
git lfs pull
```

Install build prerequisites on Linux:

```bash
# Arch Linux
sudo pacman -S --needed base-devel cmake ninja git git-lfs \
    libx11 libxrandr libxcursor libxinerama libxi mesa

# Debian/Ubuntu
sudo apt-get install build-essential cmake ninja-build git git-lfs \
    libgl1-mesa-dev libx11-dev libxrandr-dev libxcursor-dev libxinerama-dev libxi-dev
```

## Building

### Configure and Build

```bash
# Ninja + Release (recommended; use debug-ninja for ImGui debug UI)
cmake --preset release-ninja
cmake --build --preset build-release-ninja

# Debug build (requires the ImGui submodule)
cmake --preset debug-ninja
cmake --build --preset build-debug-ninja

# Visual Studio 2022 x64 (Windows)
cmake --preset vs2022-x64
cmake --build --preset build-vs2022-release
```

### Build Targets

```bash
# Build engine library only
cmake --build --preset build-release-ninja --target engine

# Build atmospheric demo example
cmake --build --preset build-release-ninja --target atmospheric_demo

# Build all targets
cmake --build --preset build-release-ninja
```

The demo binary is written to `out/build/<preset>/bin/atmospheric_demo` on Linux and
`out/build/<preset>/bin/atmospheric_demo.exe` on Windows. Run it with a working directory
containing `assets/` or rely on the copied assets beside the binary.

### Run Tests

```bash
ctest --preset test-release-ninja --output-on-failure
ctest --preset test-debug-ninja --output-on-failure

# Windows Visual Studio presets (after cmake --build --preset build-vs2022-...)
ctest --preset test-vs2022-debug --output-on-failure
ctest --preset test-vs2022-release --output-on-failure
```

### Continuous Integration

GitHub Actions runs `.github/workflows/ci.yml` for pull requests and workflow dispatches:
- **Linux (Ubuntu)**: Debug and Release Ninja builds and CTest suites with X11/OpenGL packages.
- **Windows (MSVC)**: Debug and Release Visual Studio 2022 builds and CTest suites.

CI checks out the ImGui submodule recursively and pulls Git LFS assets before building.

## Usage

### Basic Example

```cpp
#include <engine/engine.hpp>

int main() {
    // Register runtimes before creating engine
    engine::RuntimeFactory::registerRuntime(engine::RuntimeId::Menu, []() {
        return std::make_unique<MenuRuntime>();
    });
    
    // Create and run engine runtime
    EngineRuntime runtime;
    return runtime.run();
}
```

### Using the Engine Library

Link against the `engine` library in your CMakeLists.txt:

```cmake
target_link_libraries(your_app PRIVATE engine)
```

## Examples

The `examples/atmospheric_demo/` directory contains a comprehensive demo application showcasing:

- Menu system with settings overlay
- Atmospheric exploration runtime
- Visual novel prototype system
- Scene transitions and loading screens
- Player movement and camera controls

## License

See [LICENSE](LICENSE) for details.
