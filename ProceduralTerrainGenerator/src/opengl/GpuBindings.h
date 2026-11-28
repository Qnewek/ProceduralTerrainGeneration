#pragma once

//Binding points of all shaders in one place: texture units, uniform blocks and shader storage blocks.
//res/shaders/common/bindings.glsl holds the same numbers for GLSL (layout(binding = ...)); a change goes into both.
//
//Texture units stay within 0..15: OpenGL 4.5 guarantees 16 per stage (GL_MAX_TEXTURE_IMAGE_UNITS, GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS).
//Units 13..15 are bound once per frame and read by every lit shader, so nothing else may use them. Units 0..12 are bound before
//every draw or dispatch that reads them; passes that never run together share them (the terrain uses 0..7, the other passes 7..12).
//Image units (glBindImageTexture) are a separate set, numbered per compute shader.
namespace binding {
	namespace unit {
		//Terrain (TerrainView, ChunkWorld): the height layers (TerrainView::Layer), the maps of the surface and the materials
		constexpr int terrainHeight = 0;		//TerrainView::Layer::TERRAIN
		constexpr int overlayHeight = 1;		//TerrainView::Layer::OVERLAY
		constexpr int biomeColors = 2;			//TerrainView::Layer::BIOMES
		constexpr int surface = 3;
		constexpr int materialAlbedo = 4;
		constexpr int materialDetail = 5;
		constexpr int splat = 6;
		constexpr int landCover = 7;

		//Compute passes reading one map (surface pass, erosion, noise preview)
		constexpr int computeSource = 0;

		//Plants (VegetationModels)
		constexpr int plantAlbedo = 7;
		constexpr int plantDetail = 8;
		constexpr int impostorAlbedo = 9;
		constexpr int impostorNormal = 10;

		//Water (WaterSurface): the height map under it, copies of the scene, lowest height of the chunk under the quad
		constexpr int waterHeight = 8;
		constexpr int sceneColor = 9;
		constexpr int sceneDepth = 10;
		constexpr int waterLowest = 11;

		//Grass placement (GrassLayer): the maps of a ground chunk
		constexpr int grassHeight = 8;
		constexpr int grassSurface = 9;
		constexpr int grassSplat = 10;

		//Clouds (Clouds): the noises and the copied depth while marching, the history while resolving, the result while compositing
		constexpr int cloudShape = 8;
		constexpr int cloudDetail = 9;
		constexpr int cloudDepth = 10;
		constexpr int cloudHistory = 8;
		constexpr int cloudImage = 12;

		//Rivers (RiverMap), bound before every generation dispatch
		constexpr int riverMap = 8;
		constexpr int riverLevels = 9;

		//Bound once per frame, read by every lit shader
		constexpr int cloudWeather = 13;		//Clouds
		constexpr int skyView = 14;				//Sky
		constexpr int shadow = 15;				//FrameUniforms / ShadowMap

		constexpr int count = 16;
	}

	//Uniform blocks
	namespace ubo {
		constexpr int terrainMaterials = 0;		//TerrainMaterials::Block
		constexpr int frame = 1;				//FrameUniforms::Block
	}

	//Shader storage blocks (OpenGL 4.5 guarantees 8 per compute shader: GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS)
	namespace ssbo {
		//Generation (GpuHeightGenerator)
		constexpr int worldInput = 0;
		constexpr int biomeTable = 1;
		constexpr int classMasks = 2;

		//Erosion (GpuErosion, droplets)
		constexpr int erosionHeights = 0;
		constexpr int droplets = 1;

		//Grass (GrassLayer)
		constexpr int blades = 0;
		constexpr int bladeCommand = 1;

		//Plant culling (VegetationLayer, cull_compute.shader)
		constexpr int cullPlaced = 0;
		constexpr int cullRanges = 1;
		constexpr int cullClassified = 2;
		constexpr int cullGroups = 3;			//counts, then offsets
		constexpr int cullTables = 4;			//models, variants, groups of the mesh and impostor commands
		constexpr int cullCommands = 5;			//mesh commands, then impostor commands
		constexpr int cullDrawn = 6;
		constexpr int cullCount = 7;

		constexpr int computeLimit = 8;
	}

	static_assert(unit::cloudWeather < unit::count && unit::skyView < unit::count && unit::shadow < unit::count, "texture units must stay within 0..15");
	static_assert(unit::landCover < unit::cloudWeather && unit::impostorNormal < unit::cloudWeather && unit::waterLowest < unit::cloudWeather
		&& unit::grassSplat < unit::cloudWeather && unit::cloudImage < unit::cloudWeather && unit::riverLevels < unit::cloudWeather,
		"per-draw units must stay below the units bound once per frame");
	static_assert(ssbo::cullCount <= ssbo::computeLimit, "a compute shader may use at most 8 storage blocks");
}
