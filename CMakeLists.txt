cmake_minimum_required(VERSION 3.25)
project(ProceduralTerrainGenerator LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PTG_BUILD_APP "Build the OpenGL desktop application and its GPU tools" ${WIN32})
option(PTG_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer on GCC/Clang" OFF)
option(PTG_USE_PCH "Precompiled headers (glm, imgui, nlohmann/json, doctest)" ON)

# Static CRT, matches the x64-windows-static vcpkg triplet used by the presets
if(MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(PTG_BUILD_APP)
	find_package(OpenGL REQUIRED)
	find_package(GLEW REQUIRED)
	find_package(glfw3 CONFIG REQUIRED)
	find_package(imgui CONFIG REQUIRED)
	find_package(implot CONFIG REQUIRED)
endif()
find_package(glm CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(lodepng CONFIG REQUIRED)
find_package(Stb REQUIRED)
find_package(doctest CONFIG REQUIRED)
find_package(TIFF REQUIRED)
# Compression of the project files (MapProject)
find_package(ZLIB REQUIRED)
find_package(meshoptimizer CONFIG REQUIRED)
# cgltf is a single header (the implementation is compiled in VegetationMesh.cpp)
find_path(CGLTF_INCLUDE_DIRS "cgltf.h" REQUIRED)
if(NOT MSVC)
	# std::execution::par of GCC runs on TBB
	find_package(TBB REQUIRED)
endif()

set(PTG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/ProceduralTerrainGenerator)
set(PTG_SRC ${PTG_DIR}/src)

# Warnings as errors for our own code; dependency headers are included as external (no warnings)
function(ptg_set_warnings target)
	if(MSVC)
		target_compile_options(${target} PRIVATE /W4 /WX /permissive-)
	else()
		target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
	endif()
endfunction()

function(ptg_set_sanitizers target)
	if(PTG_ENABLE_SANITIZERS AND NOT MSVC)
		target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
		target_link_options(${target} PRIVATE -fsanitize=address,undefined)
	endif()
endfunction()

# Our own target: warnings, sanitizers and precompiled headers (the headers after the target name; none = no precompiled header)
function(ptg_own_target target)
	ptg_set_warnings(${target})
	ptg_set_sanitizers(${target})
	if(PTG_USE_PCH AND ARGN)
		target_precompile_headers(${target} PRIVATE ${ARGN})
	endif()
endfunction()

# Third-party code kept in the repository (stb_image implementation)
add_library(ptg_vendor STATIC
	${PTG_SRC}/vendor/stb_image/stb_image.cpp
)
target_include_directories(ptg_vendor SYSTEM PUBLIC ${Stb_INCLUDE_DIR})
ptg_set_sanitizers(ptg_vendor)

# ---------------------------------------------------------------------------------------------------------------------------------
# Core: world parameters, presets, maps, export and project files, without OpenGL/ImGui - used by the app, the GPU tools and the tests.
# Generation itself runs only in compute shaders (res/shaders/ComputeShaders). All parts share the header folder src/terrainGeneration.
set(PTG_CORE_PCH <vector> <string> <glm/glm.hpp>)

# Configuration (WorldConfig and its parts, splines, biome rules, presets, places, brushes) and the common file helpers
add_library(ptg_config STATIC
	${PTG_SRC}/terrainGeneration/Biome.cpp
	${PTG_SRC}/terrainGeneration/BiomePaint.cpp
	${PTG_SRC}/terrainGeneration/CameraMath.cpp
	${PTG_SRC}/terrainGeneration/FileIO.cpp
	${PTG_SRC}/terrainGeneration/LandStats.cpp
	${PTG_SRC}/terrainGeneration/ModelSets.cpp
	${PTG_SRC}/terrainGeneration/MaterialSets.cpp
	${PTG_SRC}/terrainGeneration/NestedSpline.cpp
	${PTG_SRC}/terrainGeneration/Places.cpp
	${PTG_SRC}/terrainGeneration/Preset.cpp
	${PTG_SRC}/terrainGeneration/Sculpt.cpp
	${PTG_SRC}/terrainGeneration/SplineSampling.cpp
)
target_include_directories(ptg_config PUBLIC ${PTG_SRC}/terrainGeneration)
target_link_libraries(ptg_config PUBLIC glm::glm PRIVATE nlohmann_json::nlohmann_json)
ptg_own_target(ptg_config ${PTG_CORE_PCH} <nlohmann/json.hpp>)

# Maps of the real world: georeference, GeoTIFF/PNG/SRTM/ASC reading, DEM tools, land cover, 16-bit heightmap files
add_library(ptg_gis STATIC
	${PTG_SRC}/terrainGeneration/DemTools.cpp
	${PTG_SRC}/terrainGeneration/GeoReference.cpp
	${PTG_SRC}/terrainGeneration/HeightmapExport.cpp
	${PTG_SRC}/terrainGeneration/HeightmapImport.cpp
	${PTG_SRC}/terrainGeneration/LandCover.cpp
	${PTG_SRC}/terrainGeneration/TiffFile.cpp
)
target_link_libraries(ptg_gis PUBLIC ptg_config PRIVATE lodepng TIFF::TIFF)
if(NOT MSVC)
	target_link_libraries(ptg_gis PRIVATE TBB::tbb)
endif()
ptg_own_target(ptg_gis ${PTG_CORE_PCH})

# River networks (priority flood, D8 flow, lakes, river courses)
add_library(ptg_hydrology STATIC
	${PTG_SRC}/terrainGeneration/Hydrology.cpp
)
target_link_libraries(ptg_hydrology PUBLIC ptg_config)
if(NOT MSVC)
	target_link_libraries(ptg_hydrology PRIVATE TBB::tbb)
endif()
ptg_own_target(ptg_hydrology ${PTG_CORE_PCH})

# Meshes: terrain meshes and their levels of detail, GLB/OBJ files, vegetation models (glTF) and their levels of detail
add_library(ptg_mesh STATIC
	${PTG_SRC}/terrainGeneration/MeshFile.cpp
	${PTG_SRC}/terrainGeneration/TerrainMesh.cpp
	${PTG_SRC}/terrainGeneration/VegetationMesh.cpp
	${PTG_SRC}/terrainGeneration/AssetImport.cpp
)
target_include_directories(ptg_mesh SYSTEM PRIVATE ${CGLTF_INCLUDE_DIRS})
target_link_libraries(ptg_mesh PUBLIC ptg_config PRIVATE ptg_vendor nlohmann_json::nlohmann_json meshoptimizer::meshoptimizer)
ptg_own_target(ptg_mesh ${PTG_CORE_PCH} <nlohmann/json.hpp>)

# Export pack: manifest, material and biome maps, meshes, plant placement and its files, engine import files
add_library(ptg_export STATIC
	${PTG_SRC}/terrainGeneration/EngineExport.cpp
	${PTG_SRC}/terrainGeneration/ExportManifest.cpp
	${PTG_SRC}/terrainGeneration/MaterialExport.cpp
	${PTG_SRC}/terrainGeneration/MeshExport.cpp
	${PTG_SRC}/terrainGeneration/VegetationExport.cpp
	${PTG_SRC}/terrainGeneration/VegetationPlacement.cpp
)
target_link_libraries(ptg_export PUBLIC ptg_config ptg_gis ptg_hydrology ptg_mesh PRIVATE ptg_vendor nlohmann_json::nlohmann_json lodepng)
ptg_own_target(ptg_export ${PTG_CORE_PCH} <nlohmann/json.hpp>)

# Imported map projects: .ptgmap files, editing and its history, biomes from the map, plants placed by hand
add_library(ptg_project STATIC
	${PTG_SRC}/terrainGeneration/MapBiomes.cpp
	${PTG_SRC}/terrainGeneration/MapEdit.cpp
	${PTG_SRC}/terrainGeneration/MapProject.cpp
	${PTG_SRC}/terrainGeneration/MapProjectSession.cpp
	${PTG_SRC}/terrainGeneration/PlacedPlants.cpp
)
target_link_libraries(ptg_project PUBLIC ptg_config ptg_gis ptg_export PRIVATE nlohmann_json::nlohmann_json ZLIB::ZLIB)
if(NOT MSVC)
	target_link_libraries(ptg_project PRIVATE TBB::tbb)
endif()
ptg_own_target(ptg_project ${PTG_CORE_PCH} <nlohmann/json.hpp>)

# All of the core in one target
add_library(ptg_core INTERFACE)
target_link_libraries(ptg_core INTERFACE ptg_config ptg_gis ptg_hydrology ptg_mesh ptg_export ptg_project)

# Paths of the platform: where res/ is (next to the exe, the working directory, then this source folder)
add_library(ptg_platform STATIC
	${PTG_SRC}/platform/ResourceDir.cpp
)
target_include_directories(ptg_platform PUBLIC ${PTG_SRC}/platform)
target_compile_definitions(ptg_platform PRIVATE PTG_RESOURCE_DIR="${PTG_DIR}")
ptg_own_target(ptg_platform)

if(PTG_BUILD_APP)
	# -----------------------------------------------------------------------------------------------------------------------------
	# Rendering: OpenGL wrappers, generation and erosion on the GPU, terrain, water, vegetation, sky, camera and light - without ImGui
	# (their settings are edited by src/ui/RenderPanels)
	add_library(ptg_render STATIC
		${PTG_SRC}/opengl/AsyncRead.cpp
		${PTG_SRC}/opengl/ChunkWorld.cpp
		${PTG_SRC}/opengl/Clouds.cpp
		${PTG_SRC}/opengl/FrameUniforms.cpp
		${PTG_SRC}/opengl/GpuErosion.cpp
		${PTG_SRC}/opengl/GpuHeightGenerator.cpp
		${PTG_SRC}/opengl/GpuQuery.cpp
		${PTG_SRC}/opengl/GpuSculpt.cpp
		${PTG_SRC}/opengl/GpuSurfacePass.cpp
		${PTG_SRC}/opengl/GrassLayer.cpp
		${PTG_SRC}/opengl/IndexBuffer.cpp
		${PTG_SRC}/opengl/NoisePreview.cpp
		${PTG_SRC}/opengl/PatchGrid.cpp
		${PTG_SRC}/opengl/Renderer.cpp
		${PTG_SRC}/opengl/RiverMap.cpp
		${PTG_SRC}/opengl/Shader.cpp
		${PTG_SRC}/opengl/ShadowMap.cpp
		${PTG_SRC}/opengl/Sky.cpp
		${PTG_SRC}/opengl/TerrainMaterials.cpp
		${PTG_SRC}/opengl/TerrainView.cpp
		${PTG_SRC}/opengl/TextureClass.cpp
		${PTG_SRC}/opengl/VegetationLayer.cpp
		${PTG_SRC}/opengl/VegetationModels.cpp
		${PTG_SRC}/opengl/VertexArray.cpp
		${PTG_SRC}/opengl/VertexBuffer.cpp
		${PTG_SRC}/opengl/WaterSurface.cpp
		${PTG_SRC}/scene/Camera.cpp
		${PTG_SRC}/scene/LightSource.cpp
	)
	target_include_directories(ptg_render PUBLIC ${PTG_SRC}/opengl ${PTG_SRC}/scene)
	target_link_libraries(ptg_render PUBLIC ptg_core OpenGL::GL GLEW::GLEW glfw PRIVATE ptg_vendor nlohmann_json::nlohmann_json)
	ptg_own_target(ptg_render ${PTG_CORE_PCH} <nlohmann/json.hpp>)

	# The application: window, modes, ImGui panels
	add_executable(ProceduralTerrainGenerator
		${PTG_SRC}/Application.cpp
		${PTG_SRC}/platform/FileDialog.cpp
		${PTG_SRC}/subSystems/AppServices.cpp
		${PTG_SRC}/subSystems/MapBiomesPipeline.cpp
		${PTG_SRC}/subSystems/MapBrushController.cpp
		${PTG_SRC}/subSystems/MapFileBrowser.cpp
		${PTG_SRC}/subSystems/MapHydrologyController.cpp
		${PTG_SRC}/subSystems/MapVegetationController.cpp
		${PTG_SRC}/subSystems/MapImportEdit.cpp
		${PTG_SRC}/subSystems/MapImportSys.cpp
		${PTG_SRC}/subSystems/NoiseBasedGenerationSys.cpp
		${PTG_SRC}/subSystems/TerrainGenApp.cpp
		${PTG_SRC}/subSystems/TerrainGenerationSys.cpp
		${PTG_SRC}/telemetry/FrameMetrics.cpp
		${PTG_SRC}/ui/AssetImportPanel.cpp
		${PTG_SRC}/ui/BiomeEditor.cpp
		${PTG_SRC}/ui/BiomeSettingsPanel.cpp
		${PTG_SRC}/ui/EditorCamera.cpp
		${PTG_SRC}/ui/ErosionPanel.cpp
		${PTG_SRC}/ui/ExportPanel.cpp
		${PTG_SRC}/ui/MapLabels.cpp
		${PTG_SRC}/ui/ViewportProjector.cpp
		${PTG_SRC}/ui/RiverSettingsPanel.cpp
		${PTG_SRC}/ui/SplineEditorPanel.cpp
		${PTG_SRC}/ui/MaterialsPanel.cpp
		${PTG_SRC}/ui/NestedSplineEditor.cpp
		${PTG_SRC}/ui/PackPicker.cpp
		${PTG_SRC}/ui/PanelTabs.cpp
		${PTG_SRC}/ui/PlacesPanel.cpp
		${PTG_SRC}/ui/PresetPanel.cpp
		${PTG_SRC}/ui/RenderPanels.cpp
		${PTG_SRC}/ui/SendToImported.cpp
		${PTG_SRC}/ui/VegetationModelsPanel.cpp
		${PTG_SRC}/ui/utilities.cpp
	)
	target_include_directories(ProceduralTerrainGenerator PRIVATE
		${PTG_SRC}/subSystems
		${PTG_SRC}/telemetry
		${PTG_SRC}/ui
	)
	target_link_libraries(ProceduralTerrainGenerator PRIVATE
		ptg_render
		ptg_platform
		ptg_vendor
		imgui::imgui
		implot::implot
		nlohmann_json::nlohmann_json
		lodepng
	)
	if(WIN32)
		target_link_libraries(ProceduralTerrainGenerator PRIVATE comdlg32 ole32 shell32 uuid)
	endif()
	ptg_own_target(ProceduralTerrainGenerator ${PTG_CORE_PCH} <nlohmann/json.hpp> <imgui.h>)

	# GPU tools, each its own program next to the application: generation checks (also on CI with Mesa llvmpipe),
	# vegetation preview and benchmark
	add_executable(ptg_gpu_check
		${PTG_SRC}/tools/GpuCheckMain.cpp
		${PTG_SRC}/tools/GpuHeightCheck.cpp
	)
	target_include_directories(ptg_gpu_check PRIVATE ${PTG_SRC}/tools)
	target_link_libraries(ptg_gpu_check PRIVATE ptg_render ptg_platform)
	ptg_own_target(ptg_gpu_check ${PTG_CORE_PCH})

	add_executable(ptg_veg_tools
		${PTG_SRC}/tools/VegetationToolsMain.cpp
		${PTG_SRC}/tools/VegetationCheck.cpp
		${PTG_SRC}/tools/VegetationBench.cpp
	)
	target_include_directories(ptg_veg_tools PRIVATE ${PTG_SRC}/tools)
	target_link_libraries(ptg_veg_tools PRIVATE ptg_render ptg_platform lodepng)
	ptg_own_target(ptg_veg_tools ${PTG_CORE_PCH})

	# Installed copy: the programs with res/ next to them (found there first, platform/ResourceDir)
	install(TARGETS ProceduralTerrainGenerator ptg_gpu_check ptg_veg_tools RUNTIME DESTINATION .)
	install(DIRECTORY ${PTG_DIR}/res DESTINATION .)
endif()

# ---------------------------------------------------------------------------------------------------------------------------------
# Unit tests of the core, run with: ctest --preset x64-release
enable_testing()
add_executable(ptg_tests
	${PTG_DIR}/tests/BiomeTests.cpp
	${PTG_DIR}/tests/CameraMathTests.cpp
	${PTG_DIR}/tests/DemToolsTests.cpp
	${PTG_DIR}/tests/EngineExportTests.cpp
	${PTG_DIR}/tests/EnginePackTests.cpp
	${PTG_DIR}/tests/ExportManifestTests.cpp
	${PTG_DIR}/tests/FlightRecordTests.cpp
	${PTG_DIR}/tests/FrustumTests.cpp
	${PTG_DIR}/tests/GenerationJobTests.cpp
	${PTG_DIR}/tests/GridTests.cpp
	${PTG_DIR}/tests/HeightmapExportTests.cpp
	${PTG_DIR}/tests/HeightmapImportTests.cpp
	${PTG_DIR}/tests/HydrologyTests.cpp
	${PTG_DIR}/tests/ImpostorTests.cpp
	${PTG_DIR}/tests/LandStatsTests.cpp
	${PTG_DIR}/tests/MapBiomesTests.cpp
	${PTG_DIR}/tests/BiomePaintTests.cpp
	${PTG_DIR}/tests/GeoReferenceTests.cpp
	${PTG_DIR}/tests/LandCoverTests.cpp
	${PTG_DIR}/tests/MapEditTests.cpp
	${PTG_DIR}/tests/MapProjectTests.cpp
	${PTG_DIR}/tests/MapProjectSessionTests.cpp
	${PTG_DIR}/tests/MaterialExportTests.cpp
	${PTG_DIR}/tests/MeshExportTests.cpp
	${PTG_DIR}/tests/MeshFileTests.cpp
	${PTG_DIR}/tests/ModelSetsTests.cpp
	${PTG_DIR}/tests/MaterialSetsTests.cpp
	${PTG_DIR}/tests/AssetImportTests.cpp
	${PTG_DIR}/tests/NestedSplineTests.cpp
	${PTG_DIR}/tests/PermutationTests.cpp
	${PTG_DIR}/tests/PlacedPlantsTests.cpp
	${PTG_DIR}/tests/PlacesTests.cpp
	${PTG_DIR}/tests/PresetTests.cpp
	${PTG_DIR}/tests/RangeAllocatorTests.cpp
	${PTG_DIR}/tests/ResourceDirTests.cpp
	${PTG_DIR}/tests/PathUtf8Tests.cpp
	${PTG_DIR}/tests/SculptTests.cpp
	${PTG_DIR}/tests/SplineTests.cpp
	${PTG_DIR}/tests/TerrainMeshTests.cpp
	${PTG_DIR}/tests/RollingStatsTests.cpp
	${PTG_DIR}/tests/VegetationMeshTests.cpp
	${PTG_DIR}/tests/VegetationExportTests.cpp
	${PTG_DIR}/tests/VegetationPlacementTests.cpp
	${PTG_DIR}/tests/TestMain.cpp
)
target_include_directories(ptg_tests PRIVATE ${PTG_SRC}/telemetry)
# Files the tests read (tests/data), e.g. the light set.json pinned by tools/test_fetchers.py
target_compile_definitions(ptg_tests PRIVATE PTG_TESTS_DIR="${PTG_DIR}/tests")
# cgltf reads the exported .glb files back (its implementation is in ptg_mesh)
target_include_directories(ptg_tests SYSTEM PRIVATE ${CGLTF_INCLUDE_DIRS})
target_link_libraries(ptg_tests PRIVATE ptg_core ptg_platform doctest::doctest lodepng nlohmann_json::nlohmann_json TIFF::TIFF)
ptg_own_target(ptg_tests ${PTG_CORE_PCH} <doctest/doctest.h>)
# TestMain defines DOCTEST_CONFIG_IMPLEMENT before doctest.h, which a precompiled doctest.h would come before
set_source_files_properties(${PTG_DIR}/tests/TestMain.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
include(doctest)
doctest_discover_tests(ptg_tests)

# GPU tools as tests with the label "gpu" (they need OpenGL 4.5): the default test presets leave them out,
# ctest --preset x64-release-gpu runs them. CI runs ptg_gpu_check itself, copied next to Mesa llvmpipe
if(PTG_BUILD_APP)
	add_test(NAME gpu_check COMMAND ptg_gpu_check --no-timings)
	add_test(NAME vegetation_preview COMMAND ptg_veg_tools --vegetation-preview ${CMAKE_CURRENT_BINARY_DIR}/vegetation_preview)
	set_tests_properties(gpu_check vegetation_preview PROPERTIES LABELS gpu TIMEOUT 3600)
endif()
