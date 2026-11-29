# Procedural Terrain Generator

[![Build](https://github.com/Qnewek/ProceduralTerrainGeneration/actions/workflows/build.yml/badge.svg)](https://github.com/Qnewek/ProceduralTerrainGeneration/actions/workflows/build.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)
![OpenGL](https://img.shields.io/badge/OpenGL-4.5%20Core-green)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64%20%7C%20Linux%20Core%20CI-lightgrey)

Desktop application (**C++20 / OpenGL 4.5**) for real-time **procedural terrain generation** and **real-world DEM editing** with GPU compute pipelines, hydraulic erosion, hydrology, continuous biomes, instanced vegetation, volumetric atmosphere/clouds, and engine export packs for **Unity** and **Godot 4**. UI built with **Dear ImGui** and **ImPlot**.

<!-- Ready-to-enable gallery: capture the files into docs/screenshots/ and remove the comment markers below.
![TerrainGen 3D overview](docs/screenshots/terrain_hero.png)

<details>
<summary>More screenshots (Biome editor, Imported DEM, Erosion, Asset sets, Engine export)</summary>

| Biome & Spline Editors | Imported Map (DEM) |
|---|---|
| ![Biome editor](docs/screenshots/biome_editor.png) | ![Imported DEM](docs/screenshots/imported_dem.png) |

| Erosion Comparison | Light Asset Set (Kenney) |
|---|---|
| ![Erosion comparison](docs/screenshots/erosion_compare.png) | ![Asset sets](docs/screenshots/asset_sets.png) |

| Godot 4 / Unity Import | |
|---|---|
| ![Engine export](docs/screenshots/engine_export.png) | |

</details>
-->

## Modes & Workflow

| Mode | Purpose |
|------|---------|
| **TerrainGen** | Multi-noise procedural worlds (`continentalness`, `mountainousness`, `weirdness`) with live spline / nested-spline & 6D biome editors, infinite chunked quadtree world + linked partial finite map, rivers, erosion, vegetation, grass, shadows, and export packs. |
| **Noise heightmap** | Single fractal Simplex noise playground with side-by-side GPU hydraulic erosion comparison (**Droplet** vs **Virtual pipes + thermal**). |
| **Imported map** | Real-world DEM & heightmap editor (`.png`, `.r16`, GeoTIFF, `.hgt`, `.asc`) with GPU sculpt brushes, biome painting, GeoTIFF land-cover masking (e.g., ESA WorldCover), automatic & hand-placed vegetation, river overlay, undo/redo history, compressed `.ptgmap` projects, and export packs. |

## Features

- **GPU Compute Generation**
  - **Noise heightmap mode**: Fractal [Simplex noise](https://thebookofshaders.com/11) with fBm, ridged multifractal, island masks, domain warping, gradient-damped octaves (`slopeErosion`), and terraces.
  - **TerrainGen mode**: Multi-noise terrain combined via **Linear**, **Spline**, **Layered**, or **Nested spline** (`C -> M -> W`) curves edited live in ImPlot.
  - **Chunked infinite world & partial maps**: Distance-sorted quadtree chunks (`128x128`) with LOD skirts, frustum culling (CPU + TCS), and a movable partial finite map linked to the infinite world (`worldOrigin`).

- **Biomes, Hydrology & Environment**
  - **Continuous 6D biomes**: 18 default biomes over `(continentalness, mountainousness, weirdness, temperature, humidity, elevation)` with live parameter-space editor, Whittaker diagram, elevation/coastal climate, terrain modifiers, and up to 4 PBR surface materials per biome (triplanar sampling, height-based blending, anti-tiling).
  - **Rivers & lakes (`REGION` and `NOISE`)**: Priority-flood hydrology (`Hydrology`), D8 flow accumulation, meanders, waterfalls/foam, screen-space reflection water (`WaterSurface`), volumetric 3D clouds with temporal smoothing (`Clouds`), Rayleigh/Mie/ozone atmospheric sky LUT (`Sky`), and 4-cascade sun shadows (`ShadowMap`).
  - **Instanced vegetation & grass**: Deterministic metre-grid placement (`TREES`, `SHRUBS`, `ROCKS`) with GPU frustum/LOD indirect culling (`meshoptimizer` LODs + hemi-octahedral impostors) and per-blade grass compute pass.

- **Asset Sets & In-App Import**
  - **Switchable model sets** (`res/vegetation/sets/<id>/set.json`): Per-kind stand-ins (`tree` / `shrub` / `rock`), per-model scale, embedded glTF/GLB images, `baseColorFactor`, and isolated cache/export naming so presets, biomes, and `.ptgmap` projects remain compatible across sets.
  - **Switchable texture sets** (`res/textures/sets/<id>/set.json`): Up to 16 materials per set, fallback material mapping, configurable layer resolution with resampling, and asynchronous background decoding.
  - **In-app UI import** (`Add model...`, `Add material...`, `New set from folder...`): Copies `.gltf` (with referenced buffers/textures) or `.glb` models and PBR texture folders (auto-matching `ambientCG` / `Poly Haven` map names, preferring OpenGL normal maps) without modifying tracked repo files (`*.user.json` overrides; active sets stored in `settings/assets.json`).

- **GPU Hydraulic Erosion**
  - Two GPU compute solvers: **Droplet** particle erosion and **Virtual pipes + thermal erosion**, available in both procedural and imported-map workflows.

- **Imported Map Mode & Projects (`.ptgmap`)**
  - Import real-world heightmaps and DEMs: **16-bit PNG**, headerless **R16/RAW**, **GeoTIFF** (with UTM / ETRS89 / PUWG 1992 / PUWG 2000 / WGS84 georeferencing), **SRTM `.hgt`**, and **ESRI `.asc` + `.prj`**.
  - Interactive GPU sculpting brushes (`Raise`, `Lower`, `Smooth`, `Flatten`, `Noise`), biome painting brush, GeoTIFF land-cover classification, automatic & hand-placed vegetation brushes, river overlay, undo/redo history, and zlib-compressed `.ptgmap` project files.

- **Export Packs & Engine Importers**
  - Export packs to `exports/<name>/`: **PNG16**, **R16**, **32-bit float EXR** heightmaps, **RGBA8 splat** and per-material weight maps, biome ID/color maps, tiled multi-LOD **GLB/OBJ** meshes + water meshes, `<name>_vegetation.json` + GLB LOD models, and `<name>.json` manifests.
  - Bundled importers in [ProceduralTerrainGenerator/res/engine/README.md](ProceduralTerrainGenerator/res/engine/README.md): **Unity Editor** (`Tools > PTG > Import pack...`) and **Godot 4.3+ EditorPlugin** (`Project > Tools > Import PTG pack...`).

## Architecture Overview

```mermaid
flowchart LR
    UI["Dear ImGui / ImPlot UI"] --> Modes["Modes: TerrainGen / Noise / Imported map"]
    Modes --> Render["ptg_render (OpenGL 4.5: Compute, ChunkWorld, PBR, Water, Sky, Clouds, Shadows)"]
    Modes --> Core["ptg_core (GL-free: Config, GIS, Hydrology, Meshes, Asset Sets, Export)"]
    Core --> Export["Export Packs -> Unity & Godot 4 Importers"]
```

| Target | Role |
|--------|------|
| `ptg_core` | Aggregate static libraries (`ptg_config`, `ptg_gis`, `ptg_hydrology`, `ptg_mesh`, `ptg_export`, `ptg_project`) with no OpenGL/ImGui dependency; tested on Windows and Linux. |
| `ptg_platform` | Resource directory resolution and UTF-8 path helpers. |
| `ptg_render` | OpenGL 4.5 renderer, compute passes, chunked LOD terrain, materials, vegetation, grass, water, shadows, sky, and clouds. |
| `ProceduralTerrainGenerator` | Main desktop application executable. |
| `ptg_gpu_check` | Headless OpenGL 4.5 compute verification tool (ranges, determinism, LOD bit-parity, biomes, rivers, erosion, sculpt brushes). |
| `ptg_veg_tools` | Vegetation LOD contact-sheet previewer and forest rendering benchmark (`--vegetation-preview`, `--vegetation-bench`). |
| `ptg_tests` | `doctest` unit test suite for `ptg_core`, `ptg_platform`, and telemetry. |

## Performance Highlights

Measured in Release on **RTX 2060 / i5-9600K** (see [docs/ROADMAP.md](docs/ROADMAP.md) for full methodology):

- **Terrain compute generation (`LAYERED`, GPU vs 6-thread CPU):**
  - `512²`: **0.38 ms** GPU vs `41 ms` CPU
  - `1024²`: **1.23 ms** GPU vs `169 ms` CPU
  - `2048²`: **5.26 ms** GPU vs `736 ms` CPU
  - `4096²`: **20.3 ms** GPU vs `2702 ms` CPU
- **Infinite world flight (TerrainGen + biomes, 4 km render distance):** ~**243 FPS** average, worst frame `13.86 ms`, `0` frames > 20 ms, `0` hole frames.
- **Asset set scaling (`ptg_veg_tools --vegetation-bench`, 22,437 plants at 1080p):**
  - Default Poly Haven meshes: `45.7 M` tris, `11.40 ms` vegetation / `2.84 ms` shadows
  - Default Poly Haven with impostors: `1.76 M` tris, `1.76 ms` vegetation / `1.62 ms` shadows
  - Light low-poly Kenney set (meshes): `0.81 M` tris, `0.65 ms` vegetation / `0.66 ms` shadows

## Optional Assets (CC0) & Light Set

Downloaded textures and 3D plant/rock models are excluded from git and stored locally under `ProceduralTerrainGenerator/res/textures/` and `ProceduralTerrainGenerator/res/vegetation/`:

```bash
python tools/fetch_textures.py             # Default 2K PBR terrain textures (Poly Haven / ambientCG)
python tools/fetch_textures.py --set light # Light 1K set resampled to 512 px (~47 MB vs 182 MB)
python tools/fetch_models.py               # Default vegetation & rock glTF models (Poly Haven)
```

Custom models and texture packs (such as the CC0 [Kenney Nature Kit](https://kenney.nl/assets/nature-kit)) can be imported directly inside the app via **Vegetation → Add models** and **Materials → Add materials**.

## Building & Installing

All third-party dependencies are managed via [vcpkg.json](vcpkg.json) (`cgltf`, `doctest`, `glm`, `lodepng`, `meshoptimizer`, `nlohmann-json`, `stb`, `tiff`, `zlib`; desktop app feature `app`: `glew`, `glfw3`, `imgui`, `implot`).

### Windows x64 (Full Desktop App + Tools + Tests)

Requirements: Windows x64 with an **OpenGL 4.5** GPU, Visual Studio 2022 (*Desktop development with C++*), CMake, Ninja, and vcpkg.

**Quick start** from a **Developer PowerShell for VS 2022**:

```powershell
git clone https://github.com/Qnewek/ProceduralTerrainGeneration.git
cd ProceduralTerrainGeneration
python tools/fetch_textures.py   # optional CC0 PBR terrain textures
python tools/fetch_models.py     # optional CC0 vegetation & rock models
cmake --preset x64-release
cmake --build --preset x64-release
.\out\build\x64-release\ProceduralTerrainGenerator.exe
```

Build outputs are placed in `out/build/<preset>/` (presets: `x64-debug`, `x64-release`). If `res/` is not in the working directory, the executable locates `ProceduralTerrainGenerator/` automatically.

**Portable install / GitHub Releases:** `cmake --install` bundles all three executables together with `res/` into a self-contained folder that can be zipped for portable distribution:

```powershell
cmake --install out/build/x64-release --prefix install
Compress-Archive -Path install\* -DestinationPath ProceduralTerrainGenerator-win64.zip
```

### Linux (`ptg_core` + Unit Tests with ASan/UBSan)

Requirements: GCC/Clang (C++20), Ninja, `libtbb-dev`, `pkg-config`, `VCPKG_ROOT` set to a bootstrapped vcpkg checkout:

```bash
cmake --preset linux-debug-asan
cmake --build --preset linux-debug-asan
ctest --preset linux-debug-asan --output-on-failure
```

Also available: `linux-release`.

## Controls

| Input | Action |
|-------|--------|
| `W` `A` `S` `D` | Move camera horizontally (FPS flight or while holding right mouse button) |
| `Space` / `Left Shift` | Move up / down |
| `M` | Toggle FPS mouse look |
| `Esc` | Release mouse look / cancel active brush stroke |
| Right drag / `Alt` + Left drag / Middle drag | Editor camera look / orbit / pan |
| Mouse wheel | Move forward/back (or zoom to cursor in 2D map view) |
| `F` | Fit 2D map view |
| `Shift` + Mouse wheel | Adjust sculpt / paint / plant brush radius |
| `Ctrl + S` / `Ctrl + Z` / `Ctrl + Y` | Save project / Undo / Redo (`Imported map` mode) |
| `F5` | Hot-reload GLSL shaders |

## Testing & CLI Tools

- **Core unit tests (`doctest`, 459 test cases):**
  ```powershell
  ctest --preset x64-release --output-on-failure
  ```
- **GPU verification preset (requires OpenGL 4.5):**
  ```powershell
  ctest --preset x64-release-gpu --output-on-failure
  ```
- **GPU compute parity & generation checks** (runs on OpenGL 4.5 or Mesa `llvmpipe` as in CI):
  ```powershell
  out\build\x64-release\ptg_gpu_check.exe --no-timings
  ```
- **Vegetation LOD preview & forest benchmark** (supports `--model-set <id>` and `--texture-set <id>`):
  ```powershell
  out\build\x64-release\ptg_veg_tools.exe --vegetation-preview vegetation_preview
  out\build\x64-release\ptg_veg_tools.exe --vegetation-bench 1 30 - --model-set light --texture-set light
  ```
- **Python asset-fetcher unit tests:**
  ```bash
  python -m unittest discover -s tools -p "test_*.py" -v
  ```
- **CI ([.github/workflows/build.yml](.github/workflows/build.yml)):** builds Windows `x64-debug` & `x64-release`, runs all unit tests + `ptg_gpu_check --no-timings` on Mesa llvmpipe, builds `linux-debug-asan` with GCC (`-Wall -Wextra -Werror`, ASan + UBSan) + runs `ctest`, and runs Python syntax & unit checks.

## Screenshots

Screenshots are stored under `docs/screenshots/` (not yet captured).

### Capture & Upload Scheme

- **Folder:** `docs/screenshots/`
- **Format & size:** `.png` or compressed `.webp` (ideally `< 500 KB` per image; `1920x1080` or `1600x900` window capture).
- **Video / flythrough clips:** Avoid committing large GIFs to git — drag-and-drop `.mp4` clips directly into the GitHub web editor (`README.md` or Releases) so GitHub hosts the video outside git history.
- **Social preview:** Once `terrain_hero.png` is ready, upload it in **Settings → General → Social preview** on GitHub.

| File | Suggested shot |
|------|----------------|
| `terrain_hero.png` | Main 3D view in `TerrainGen`: mountains, forests, SSR water, volumetric clouds, and low-angle sun. |
| `biome_editor.png` | Whittaker diagram + spline / nested-spline editor alongside the live terrain viewport. |
| `imported_dem.png` | Real-world DEM in `Imported map` mode with rivers, land cover, or plant brush overlay. |
| `erosion_compare.png` | Side-by-side **Droplet** vs **Virtual pipes** erosion in `Noise heightmap` (or eroded copy in `TerrainGen`). |
| `asset_sets.png` | Light Kenney asset set vs default set, or the `New model set` import dialog. |
| `engine_export.png` | Exported pack imported into **Godot 4** or **Unity**. |

### Markdown Template

Uncomment the gallery block at the top of this file (or paste the template below directly under the intro paragraph once the files exist in `docs/screenshots/`):

```markdown
![TerrainGen 3D overview](docs/screenshots/terrain_hero.png)

<details>
<summary>More screenshots (Biome editor, Imported DEM, Erosion, Asset sets, Engine export)</summary>

| Biome & Spline Editors | Imported Map (DEM) |
|---|---|
| ![Biome editor](docs/screenshots/biome_editor.png) | ![Imported DEM](docs/screenshots/imported_dem.png) |

| Erosion Comparison | Light Asset Set (Kenney) |
|---|---|
| ![Erosion comparison](docs/screenshots/erosion_compare.png) | ![Asset sets](docs/screenshots/asset_sets.png) |

| Godot 4 / Unity Import | |
|---|---|
| ![Engine export](docs/screenshots/engine_export.png) | |

</details>
```

## Built With & Documentation

- **Libraries:** Dear ImGui, ImPlot, GLEW, GLFW, GLM, meshoptimizer, cgltf, stb, libtiff, lodepng, zlib, nlohmann/json, doctest.
- **Optional CC0 Assets:** [Poly Haven](https://polyhaven.com/), [ambientCG](https://ambientcg.com/), [Kenney Nature Kit](https://kenney.nl/assets/nature-kit).
- **Further reading:** Engine importer guide in [ProceduralTerrainGenerator/res/engine/README.md](ProceduralTerrainGenerator/res/engine/README.md) and detailed development history / architecture notes in [docs/ROADMAP.md](docs/ROADMAP.md) (in Polish).

## License

No `LICENSE` file is currently included in this repository (all rights reserved by default until a license file is added).
