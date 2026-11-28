#pragma once

//Plain data describing the generated world. The UI edits it, generators only read it (passed by const reference),
//so a copy of it is everything a generation job needs.
//The parts live in their own headers; a file that needs only one of them includes just that one:
#include "SplineConfig.h"	//WorldGenParameter, EvaluationMethod, SplinePoints, the NESTED tree
#include "TerrainConfig.h"	//TerrainConfig
#include "ErosionConfig.h"	//erosion::ErosionConfig
#include "BiomeConfig.h"	//BiomeParameter, BiomeConfig
#include "RiverConfig.h"	//rivers::RiverConfig

//Everything the "TerrainGen" mode generates from
struct WorldConfig {
	int width = 0, height = 0;
	TerrainConfig terrain = TerrainConfig::Default();
	BiomeConfig biomes = BiomeConfig::Default();
	rivers::RiverConfig rivers{};
	//Erosion of the partial map (not of the infinite world); the pipes height scale matches TerrainGen: height 1 = 1024 world units = 256 texels
	erosion::ErosionConfig erosion = DefaultWorldErosion();

	static erosion::ErosionConfig DefaultWorldErosion()
	{
		erosion::ErosionConfig e;
		e.pipes.heightScale = 256.0f;
		return e;
	}
};

//Everything the "Noise heightmap" mode generates from
struct NoiseMapConfig {
	int width = 0, height = 0;
	noise::NoiseConfigParameters noise{};
	erosion::ErosionConfig erosion{};
};
