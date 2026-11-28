#version 450 core

// Generates a noise or terrain height map; the terrain optionally changed by the biome modifiers (common/biomes.glsl).
// After a change run ProceduralTerrainGenerator.exe --gpu-check.

layout(local_size_x = 16, local_size_y = 16) in;

layout(r32f, binding = 0) uniform writeonly image2D outputMap;

#include "../common/noise_params.glsl"
#include "../common/world_input.glsl"

uniform int mode;
uniform vec3 layered;		// MODE_LAYERED: seaLevel, coastWidth, mountainShare (TerrainConfig)
uniform int modifyTerrain;	// 1 = the biome table is bound and its modifiers change the terrain
uniform ivec2 mapSize;
uniform ivec2 tileOrigin;	// first texel of this dispatch, large maps are generated in parts
uniform vec2 origin;		// map position of texel (0, 0)
uniform float sampleStep;	// map distance between neighbouring texels (MapArea::step)
uniform ivec2 islandSize;	// see noise.glsl

#include "../common/noise.glsl"
#include "../common/terrain.glsl"
#include "../common/biomes.glsl"
#include "../common/rivers.glsl"

float evaluateHeight(vec2 position)
{
	if (mode == MODE_NOISE) {
		return evaluateNoise(0, position.x, position.y);
	}
	Channel channel = Channel(0.0, 0.5, 0.0, 0.0);
	if (riverMethod != RIVERS_NONE) {
		channel = channelAt(position);
	}
	float height;
	if (modifyTerrain == 0) {
		height = terrainHeight(evaluateNoise(0, position.x, position.y), evaluateNoise(1, position.x, position.y), evaluateNoise(2, position.x, position.y));
	}
	else {
		// As in biome_compute.shader: biomes chosen from the height before the modifiers, with the humidity of rivers
		float values[PARAMETER_COUNT];
		for (int i = 0; i < NOISE_COUNT; i++) {
			values[i] = evaluateNoise(i, position.x, position.y);
		}
		height = terrainHeight(values[0], values[1], values[2]);
		applyClimate(values, height);
		values[4] = clamp(values[4] + riverHumidity(channel, height), -1.0, 1.0);
		height = modifyHeight(values, height, position);
	}
	// Rivers last, into the final terrain (riverMethod = RIVERS_NONE leaves it)
	return carveRivers(height, channel);
}

void main()
{
	ivec2 texel = tileOrigin + ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(texel, mapSize))) {
		return;
	}
	vec2 position = vec2(texel) * sampleStep + origin;
	imageStore(outputMap, texel, vec4(evaluateHeight(position)));
}
