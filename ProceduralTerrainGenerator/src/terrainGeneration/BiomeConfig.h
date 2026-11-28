#pragma once

#include <vector>

#include "Biome.h"
#include "Noise.h"

//Biomes of the TerrainGen mode: plain data, edited by the UI and read by the generators (part of WorldConfig.h)

//Parameters a biome is chosen by
enum class BiomeParameter {
	CONTINENTALNESS,
	MOUNTAINOUSNESS,
	WEIRDNESS,
	HUMIDITY,
	TEMPERATURE
};

struct BiomeConfig {
	noise::NoiseConfigParameters temperature{}, humidity{};

	//Biomes as ranges of the five noise values (see Biome.h); never empty. A biome id is its index here
	std::vector<biome::Biome> table = biome::DefaultBiomes();
	//Distance in the parameter space over which a biome fades into the nearest one; 0 = sharp borders
	float blendWidth = 0.08f;
	//Temperature and humidity changed by the terrain height before choosing biomes (see biome::ApplyClimate)
	biome::Climate climate{};
	//Biomes change the terrain by their modifiers (see biome::ModifyHeight); only while biomes are generated
	bool modifyTerrain = true;
	//Distance in the parameter space over which the modifiers of biomes mix; must be > 0, or the terrain would jump at borders
	float terrainBlendWidth = 0.15f;
	//Seed of the detail noise of the modifiers (one permutation table for all biomes); the material patches use it too
	int detailSeed = 1234;
	//Surface materials (see biome::MixMaterials): distance in the parameter space over which the materials of biomes mix, must be > 0;
	//how strongly the patch noise breaks a mix into patches, in [0, 1]; how sharp the edges of the patches are, >= 1;
	//wavelength of the patch noise in map texels, must be > 0
	float materialBlendWidth = 0.1f;
	float materialPatchiness = 1.0f;
	float materialPatchContrast = 4.0f;
	float materialPatchSize = 24.0f;

	//Noise of a biome-only parameter (TEMPERATURE or HUMIDITY; anything else returns temperature)
	noise::NoiseConfigParameters& Noise(BiomeParameter p) { return p == BiomeParameter::HUMIDITY ? humidity : temperature; }
	const noise::NoiseConfigParameters& Noise(BiomeParameter p) const { return p == BiomeParameter::HUMIDITY ? humidity : temperature; }

	//Default biome parameters used at startup
	static BiomeConfig Default() {
		BiomeConfig c;
		c.temperature.seed = 123;
		c.temperature.option = noise::Options::NOTHING;
		c.temperature.scale = 0.5f;
		c.temperature.constrast = 1.5f;

		c.humidity.octaves = 4;
		c.humidity.seed = 321;
		c.humidity.option = noise::Options::NOTHING;
		c.humidity.scale = 0.3f;
		c.humidity.constrast = 1.5f;
		return c;
	}
};
