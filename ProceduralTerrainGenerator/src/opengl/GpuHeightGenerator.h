#pragma once

class AsyncRead;

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "Biome.h"
#include "Grid.h"
#include "GpuQuery.h"
#include "MapBiomes.h"
#include "RiverMap.h"
#include "Shader.h"
#include "TextureClass.h"
#include "WorldConfig.h"

//Part of the map a target texture covers: texel (x, y) is map position origin + (x, y) * step
struct MapArea {
	glm::vec2 origin = glm::vec2(0.0f);
	//Map distance between neighbouring texels. An integer keeps samples on integer positions, so a coarser area
	//(power of two) has exactly the samples of the finer ones where they meet; 1 = as on the CPU
	float step = 1.0f;
	//Size of the map an island fills, starting at map position (0, 0); (0, 0) = the size of the target, as on the CPU
	glm::ivec2 islandSize = glm::ivec2(0);
};

//Rivers carved into the terrain (common/rivers.glsl), after the biome modifiers
struct RiverInput {
	const rivers::RiverConfig& config;
	//rivers::Method::REGION: the network of the region; nullptr or not Ready() = no rivers yet
	const RiverMap* map = nullptr;
};

//A map that was not generated (Imported map), for its biomes (GpuHeightGenerator::GenerateMapBiomes)
struct MapBiomeInput {
	const TextureClass& heights;	//GL_R32F, map units
	const TextureClass& climate;	//GL_RG16F of the same size: continentalness and mountainousness (mapbiomes::ComputeClimate)
	float metresPerUnit = 1.0f;		//metres of map height 1
	glm::vec2 texelMetres = glm::vec2(1.0f);	//size of a texel along x and y
	//Painted biomes (biomepaint::Layer, GL_RG8UI of the same size: R = slot, G = strength); nullptr = nothing painted
	const TextureClass* paint = nullptr;
	//Index in the table of the biome of each slot, -1 = automatic (biomepaint::SlotBiomes); ignored without paint
	std::array<int, 256> paintBiomes{};
	//Rectangle (x, y, width, height) to generate, the rest of the targets stays; width < 0 = the whole map
	glm::ivec4 region = glm::ivec4(0, 0, -1, -1);
	//Land cover class of every texel (landcover::ClassMap, GL_R8UI of the same size, 0 = none); nullptr = no land cover
	const TextureClass* classes = nullptr;
	//Allowed biomes of each class code (mapbiomes::ClassMasks, 0 = all); ignored without classes
	std::array<uint64_t, 256> classMasks{};
};

//Generates all maps of the application in compute shaders (the only implementation of the generation; --gpu-check tests it).
//Maps go to textures of any size, row y = 0 first, like HeightField. Only for the thread owning the GL context.
//The result can be sampled or read back right after a call; the work itself may still be running on the GPU.
class GpuHeightGenerator
{
public:
	GpuHeightGenerator();
	~GpuHeightGenerator();

	GpuHeightGenerator(const GpuHeightGenerator&) = delete;
	GpuHeightGenerator& operator=(const GpuHeightGenerator&) = delete;

	//@return false if a shader could not be built
	bool Initialize();
	void ReloadShaders();
	//Materials of the active material set (TerrainMaterials): biome and river bed materials past the list are generated as the fallback
	//(materialsets::Resolve), so the splat map holds only materials of the list. Not world config: the set belongs to the machine.
	//Default: every material, nothing remapped
	void SetMaterials(int count, int fallback)
	{
		materialCount = count;
		fallbackMaterial = fallback;
	}

	//Fractal simplex noise (height_compute.shader, common/noise.glsl)
	//@param target - GL_R32F
	void GenerateNoise(const noise::NoiseConfigParameters& config, const MapArea& area, TextureClass& target);
	//Terrain height from the three terrain noises by config.method. A spline is sampled into a table of 1024 values
	//and takes its end value for a noise outside [-1, 1]
	//@param target - GL_R32F
	//@param biomes - if given and biomes->modifyTerrain, the height is changed by the biome modifiers (biome::ModifyHeight)
	//@param rivers - if given, rivers are carved into the result (and with the biome modifiers their humidity changes the biomes)
	void GenerateTerrain(const TerrainConfig& config, const MapArea& area, TextureClass& target, const BiomeConfig* biomes = nullptr,
		const RiverInput* rivers = nullptr);
	//Biome of every texel from its five noise values (biome_compute.shader): temperature and humidity changed by the terrain
	//height (biome::ApplyClimate, the height computed as GenerateTerrain does), then the nearest biome of biomes.table (biome::Nearest),
	//and colors of all biomes mixed with biome::BlendWeight. Depends on the whole terrain config, so a terrain change needs new biomes
	//@param colors - colorFormat, blended color of every texel
	//@param ids - GL_R32I of the same size, id (index in the table) of the nearest biome of every texel
	//@param splat - if given, GL_RGBA8 array of splatLayers layers of the same size: share of every surface material (biome::MixMaterials),
	//	material m in layer m / 4, channel m % 4
	//@param rivers - if given, more humidity near rivers and their bed material in the splat map (as GenerateWorld with the same rivers)
	void GenerateBiomes(const BiomeConfig& biomes, const TerrainConfig& terrain, const MapArea& area, TextureClass& colors, TextureClass& ids,
		TextureClass* splat = nullptr, const RiverInput* rivers = nullptr);
	//Terrain and biomes in one pass (biome_compute.shader): the same maps as GenerateTerrain(terrain, area, height, &biomes) followed by
	//GenerateBiomes, bit for bit, but the noises and the biome table are evaluated once. Use it whenever both are needed
	//@param height - GL_R32F of the size of colors; changed by the biome modifiers if biomes.modifyTerrain
	//@param rivers - as in GenerateTerrain and GenerateBiomes; biomes are chosen from the height before the rivers
	void GenerateWorld(const TerrainConfig& terrain, const BiomeConfig& biomes, const MapArea& area, TextureClass& height,
		TextureClass& colors, TextureClass& ids, TextureClass* splat = nullptr, const RiverInput* rivers = nullptr);

	//Biomes of a map that was not generated (map_biome_compute.shader): continentalness and mountainousness from input.climate, weirdness 0,
	//temperature and humidity noises at settings.climateOrigin + texel * texelMetres, the climate from mapbiomes::ClimateHeight; then the
	//nearest biome, blended colors and the splat map as GenerateBiomes (without terrain modifiers and rivers). The size comes from colors
	//@param colors, ids, splat - as in GenerateBiomes
	void GenerateMapBiomes(const mapbiomes::Settings& settings, std::optional<float> seaLevelMetres, const MapBiomeInput& input, TextureClass& colors,
		TextureClass& ids, TextureClass* splat);
	//Coarse sample of the terrain (without rivers) over a large area, read back to the CPU (waits for the GPU), for statistics of the world
	//and the river network of a region (sample i lies at map position center - size * step / 2 + i * step)
	//@param center - map position in the middle of the sampled area
	//@param size - samples along each side
	//@param step - map texels between samples
	//@param islandSize - as in MapArea; the size of the finite map
	//@param biomes - as in GenerateTerrain
	HeightField SampleTerrain(const TerrainConfig& config, glm::vec2 center, int size, float step, glm::ivec2 islandSize, const BiomeConfig* biomes);
	//SampleTerrain without waiting for the GPU: the size x size floats arrive in read (AsyncRead::Ready, then Take)
	void StartSampleTerrain(const TerrainConfig& config, glm::vec2 center, int size, float step, glm::ivec2 islandSize, const BiomeConfig* biomes,
		AsyncRead& read);

	//Layers of a splat map: 4 materials per RGBA layer
	static constexpr int splatLayers = biome::maxMaterials / 4;
	//Format of the biome color maps (rgba8 in biome_compute.shader and map_biome_compute.shader): colors for display and the 8-bit
	//_biome_colors.png export, so 8 bits per channel are enough (a quarter of the memory of GL_RGBA32F)
	static constexpr GLenum colorFormat = GL_RGBA8;

	//Measure the GPU time of the Generate calls between them; cannot overlap another GL_TIME_ELAPSED query
	void BeginMeasure() { timer->Begin(); }
	void EndMeasure() { timer->End(); }
	//@param ms - receives the newest finished measurement, unchanged if none is ready
	void PollMeasure(double& ms);

private:
	struct Cache;

	void UploadBiomeTable(const BiomeConfig& biomes);
	//Runs height_compute.shader with the world input bound (and the biome table if modify)
	void RunHeightShader(int mode, bool modify, const MapArea& area, TextureClass& target, const RiverInput* rivers = nullptr, float waterHeight = 0.0f);
	//Runs biome_compute.shader; splat and height are written only if given
	void RunBiomeShader(const BiomeConfig& biomes, const TerrainConfig& terrain, const MapArea& area, TextureClass& colors, TextureClass& ids,
		TextureClass* splat, TextureClass* height, const RiverInput* rivers);

	int materialCount = 16;		//SetMaterials (biome::maxMaterials)
	int fallbackMaterial = 0;
	std::unique_ptr<Shader> heightShader, biomeShader, mapBiomeShader;
	//Bound as the painted biomes when there are none (1x1, slot 0)
	std::unique_ptr<TextureClass> noPaint;
	//Bound as the land cover when there is none (1x1, class 0; outside it imageLoad gives 0 too)
	std::unique_ptr<TextureClass> noClasses;
	//Masks of the class codes for map_biome_compute.shader: 256 x (low 32 bits, high 32 bits)
	unsigned int worldInput = 0, biomeTable = 0, classMaskBuffer = 0;
	std::unique_ptr<GpuQuery> timer;
	std::unique_ptr<Cache> cache;
};
