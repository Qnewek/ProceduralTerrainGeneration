#pragma once

#include "Noise.h"
#include "SplineConfig.h"

//Terrain of the TerrainGen mode: three component noises and how they make the height (part of WorldConfig.h)
struct TerrainConfig {
	noise::NoiseConfigParameters continentalness{}, mountainousness{}, weirdness{};
	SplinePoints continentalnessSpline{}, mountainousnessSpline{}, weirdnessSpline{};
	EvaluationMethod method = EvaluationMethod::LAYERED;

	//LAYERED: h = base * (1 - mountainShare) + land * amplitude * peaks * mountainShare, in [0, 1], where
	//base = continentalnessSpline(C), amplitude = mountainousnessSpline(M), peaks = peaksSpline(W),
	//land = smoothstep(seaLevel, seaLevel + coastWidth, base): mountains only grow inland from the coast.
	//seaLevel is a value of the base spline; the water surface lies at height seaLevel * (1 - mountainShare).
	//Weirdness with Ridge (gain 3, offset 1) is the fold 1 - |3|W| - 2| = peaks and valleys of Minecraft 1.18.
	float seaLevel = 0.3f;
	float coastWidth = 0.15f;
	//Relief (2026-11-13, was 0.6 and peaks from 0): most of the height range for the mountains, and weirdness shapes peaks and
	//valleys without flattening the ranges (a valley keeps 15% of the mountain height)
	float mountainShare = 0.8f;
	SplinePoints peaksSpline{ {-1.0, -0.5, 0.0, 0.5, 1.0}, {0.15, 0.3, 0.5, 0.8, 1.0} };

	//NESTED: the tree of curves and its own sea level
	NestedTerrain nested{};

	//Height of the water surface the climate of biomes is measured from: seaLevel * (1 - mountainShare) for LAYERED,
	//nested.seaLevel for NESTED; the other methods have no sea, so heights are measured from 0
	float WaterHeight() const {
		return method == EvaluationMethod::LAYERED ? seaLevel * (1.0f - mountainShare)
			: method == EvaluationMethod::NESTED ? nested.seaLevel : 0.0f;
	}
	//Whether the method has a sea at WaterHeight() (water surface, coast, climate measured from it)
	bool HasSea() const { return method == EvaluationMethod::LAYERED || method == EvaluationMethod::NESTED; }

	noise::NoiseConfigParameters& Noise(WorldGenParameter p) {
		switch (p) {
		case WorldGenParameter::MOUNTAINOUSNESS: return mountainousness;
		case WorldGenParameter::WEIRDNESS: return weirdness;
		case WorldGenParameter::CONTINENTALNESS:
		default: return continentalness;
		}
	}
	const noise::NoiseConfigParameters& Noise(WorldGenParameter p) const { return const_cast<TerrainConfig*>(this)->Noise(p); }

	SplinePoints& Spline(WorldGenParameter p) {
		switch (p) {
		case WorldGenParameter::MOUNTAINOUSNESS: return mountainousnessSpline;
		case WorldGenParameter::WEIRDNESS: return weirdnessSpline;
		case WorldGenParameter::CONTINENTALNESS:
		default: return continentalnessSpline;
		}
	}
	const SplinePoints& Spline(WorldGenParameter p) const { return const_cast<TerrainConfig*>(this)->Spline(p); }

	//Spline the current method uses for a component: LAYERED reads weirdness through peaksSpline
	SplinePoints& MethodSpline(WorldGenParameter p) {
		return method == EvaluationMethod::LAYERED && p == WorldGenParameter::WEIRDNESS ? peaksSpline : Spline(p);
	}
	const SplinePoints& MethodSpline(WorldGenParameter p) const { return const_cast<TerrainConfig*>(this)->MethodSpline(p); }

	//Default terrain used at startup and by --gpu-check
	static TerrainConfig Default() {
		TerrainConfig c;
		c.continentalness.seed = 623;
		c.continentalness.constrast = 1.5f;
		//5 octaves (2026-11-13, was 7): the finest ones only roughened the lowlands at heightScale 1024; the shape of continents keeps
		c.continentalness.octaves = 5;
		//Continents (2026-11-12): a low scale gives landmasses thousands of texels across, a low persistence fewer small islands,
		//and the coast at C = 0.15 in continentalnessSpline about 60% water (measured by the Land statistics of the Terrain tab).
		//The biome ranges of continentalness in biome::DefaultBiomes follow this spline
		c.continentalness.scale = 0.1f;
		c.continentalness.persistance = 0.4f;
		c.continentalness.option = noise::Options::NOTHING;

		c.mountainousness.seed = 262;
		c.mountainousness.constrast = 1.5f;
		c.mountainousness.scale = 0.3f;
		c.mountainousness.option = noise::Options::NOTHING;

		c.weirdness.seed = 192;
		c.weirdness.constrast = 1.5f;
		c.weirdness.RidgeGain = 3.0f;
		c.weirdness.scale = 0.2f;
		c.weirdness.option = noise::Options::NOTHING;
		c.weirdness.Ridge = true;

		c.continentalnessSpline = { {-1.0, -0.35, 0.15, 0.38, 0.65, 1.0}, {0.0, 0.1, 0.3, 0.70, 0.95, 1.0} };
		//Relief (2026-11-13): almost none at low mountainousness, rising steeply to full height in the mountain ranges
		c.mountainousnessSpline = { {-1.0, -0.4, 0.0, 0.25, 0.5, 0.8, 1.0}, {0.0, 0.0, 0.02, 0.22, 0.6, 0.88, 1.0} };
		c.weirdnessSpline = { {-1.0, -0.85, -0.6, 0.2, 0.7, 1.0}, {1.0, 0.7, 0.4, 0.2, 0.05, 0} };
		return c;
	}
};
