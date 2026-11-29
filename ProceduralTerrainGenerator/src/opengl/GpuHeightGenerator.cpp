#include "GpuHeightGenerator.h"

#include "AsyncRead.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>

#include "GpuBindings.h"
#include "MaterialSets.h"
#include "NestedSpline.h"
#include "Permutation.h"
#include "SplineSampling.h"

namespace {
	constexpr int splineSamples = 1024;
	//Size of the group in the shaders
	constexpr int localSize = 16;
	//A long dispatch can trigger the Windows GPU watchdog and freezes the desktop, so large maps go in parts
	constexpr int tileSize = 1024;

	enum Mode { MODE_NOISE = 0, MODE_LINEAR = 1, MODE_SPLINE = 2, MODE_LAYERED = 3, MODE_NESTED = 4 };

	//Layout of NoiseParams in the shaders (std430)
	struct GpuNoiseParams {
		float xoffset, yoffset, scale, contrast, redistribution, lacunarity, persistence, revertGain, ridgeGain, ridgeOffset, mixPower;
		float warpStrength, warpScale, slopeErosion, terraceSharpness;
		int32_t resolution, octaves, option, ridge, island, islandType, symmetrical, terraceSteps;
	};
	static_assert(sizeof(GpuNoiseParams) == 92);

	//Layout of the WorldInput block of both shaders (common/world_input.glsl, std430): noises in the order of biome::Parameter,
	//permutation table 5 for the detail noise of the biome modifiers, 6 for the river noise, the three terrain splines,
	//the nested curves of NESTED (nested::Flatten)
	constexpr int detailTable = 5;
	constexpr int riverTable = 6;
	struct GpuWorldInput {
		GpuNoiseParams noises[5];
		uint32_t permutations[7 * 256];
		float splines[3 * splineSamples];
		nested::GpuCurve nestedCurves[nested::maxCurves];
		nested::GpuKnot nestedKnots[nested::maxCurves * nested::maxPoints];
	};
	static_assert(sizeof(nested::GpuCurve) == 16 && sizeof(nested::GpuKnot) == 16);
	static_assert(offsetof(GpuWorldInput, nestedCurves) == 5 * sizeof(GpuNoiseParams) + 7 * 256 * 4 + 3 * splineSamples * 4);
	static_assert(sizeof(GpuWorldInput) == offsetof(GpuWorldInput, nestedKnots) + nested::maxCurves * nested::maxPoints * 16);

	//Layout of BiomeEntry in common/biomes.glsl (std430)
	struct GpuBiomeEntry {
		float ranges[2 * biome::PARAMETER_COUNT];
		float r, g, b;
		float amplitude, offset, detailAmplitude, detailSize;
		int32_t detailRidge;
		int32_t materials[biome::materialLayers];
		float materialWeights[biome::materialLayers];
	};
	static_assert(sizeof(GpuBiomeEntry) == 112);

	bool EqualNoise(const noise::NoiseConfigParameters& a, const noise::NoiseConfigParameters& b)
	{
		return a.xoffset == b.xoffset && a.yoffset == b.yoffset && a.resolution == b.resolution && a.seed == b.seed
			&& a.octaves == b.octaves && a.scale == b.scale && a.constrast == b.constrast && a.redistribution == b.redistribution
			&& a.lacunarity == b.lacunarity && a.persistance == b.persistance && a.revertGain == b.revertGain && a.option == b.option
			&& a.Ridge == b.Ridge && a.RidgeGain == b.RidgeGain && a.RidgeOffset == b.RidgeOffset
			&& a.island == b.island && a.mixPower == b.mixPower && a.islandType == b.islandType && a.symmetrical == b.symmetrical
			&& a.warpStrength == b.warpStrength && a.warpScale == b.warpScale && a.slopeErosion == b.slopeErosion
			&& a.terraceSteps == b.terraceSteps && a.terraceSharpness == b.terraceSharpness;
	}

	bool EqualSpline(const SplinePoints& a, const SplinePoints& b)
	{
		return a.cubic == b.cubic && a.x == b.x && a.y == b.y;
	}

	bool EqualNestedCurve(const NestedCurve& a, const NestedCurve& b);

	bool EqualNestedPoint(const NestedPoint& a, const NestedPoint& b)
	{
		if (a.x != b.x || a.y != b.y || a.sub.size() != b.sub.size()) {
			return false;
		}
		for (size_t i = 0; i < a.sub.size(); i++) {
			if (!EqualNestedCurve(a.sub[i], b.sub[i])) {
				return false;
			}
		}
		return true;
	}

	bool EqualNestedCurve(const NestedCurve& a, const NestedCurve& b)
	{
		if (a.cubic != b.cubic || a.points.size() != b.points.size()) {
			return false;
		}
		for (size_t i = 0; i < a.points.size(); i++) {
			if (!EqualNestedPoint(a.points[i], b.points[i])) {
				return false;
			}
		}
		return true;
	}

	bool EqualNestedTerrain(const NestedTerrain& a, const NestedTerrain& b)
	{
		return a.seaLevel == b.seaLevel && EqualNestedCurve(a.root, b.root);
	}

	void SetPermutation(uint32_t* permutations, int index, int seed)
	{
		std::array<uint8_t, 256> perm;
		noise::MakePermutation(seed, perm.data());
		std::copy(perm.begin(), perm.end(), permutations + index * 256);
	}

	void SetNoise(GpuNoiseParams* noises, uint32_t* permutations, int index, const noise::NoiseConfigParameters& n)
	{
		noises[index] = {
			n.xoffset, n.yoffset, n.scale, n.constrast, n.redistribution, n.lacunarity, n.persistance, n.revertGain, n.RidgeGain, n.RidgeOffset, n.mixPower,
			n.warpStrength, n.warpScale, n.slopeErosion, n.terraceSharpness,
			n.resolution, n.octaves, static_cast<int32_t>(n.option), n.Ridge ? 1 : 0, n.island ? 1 : 0, static_cast<int32_t>(n.islandType), n.symmetrical ? 1 : 0,
			n.terraceSteps
		};
		SetPermutation(permutations, index, n.seed);
	}

	//Fills the nested curves of NESTED; a tree the generation cannot use (a preset is checked, so only a bug) gives the one
	//of the LAYERED curves instead
	void SetNestedCurves(GpuWorldInput& input, const TerrainConfig& config)
	{
		NestedCurve scratch;
		const NestedCurve* root = &nested::RootFor(config, scratch);
		if (const std::string problem = nested::Problem(*root); !problem.empty()) {
			std::cout << "[ERROR] Nested splines: " << problem << ", the tree of the Layered curves is used\n";
			scratch = nested::FromLayered(config).root;
			root = &scratch;
			//The arrays of the buffer hold only a valid tree; anything else would be written past them
			if (!nested::Problem(scratch).empty()) {
				scratch = NestedCurve{ { { -1.0, 0.0, {} }, { 0.0, 0.0, {} }, { 1.0, 0.0, {} } }, false };
			}
		}
		const nested::Flat flat = nested::Flatten(*root);
		std::copy(flat.curves.begin(), flat.curves.end(), input.nestedCurves);
		std::copy(flat.knots.begin(), flat.knots.end(), input.nestedKnots);
	}

	//Runs the bound shader over the texels from (x0, y0) to before (x1, y1) in parts; it reads the part from the tileOrigin uniform
	//and must skip texels past the end itself
	void DispatchRect(Shader& shader, int x0, int y0, int x1, int y1)
	{
		if (x1 <= x0 || y1 <= y0) {
			return;
		}
		const bool multiTile = (x1 - x0) > tileSize || (y1 - y0) > tileSize;
		for (int y = y0; y < y1; y += tileSize) {
			const int tileEndY = std::min(y + tileSize, y1);
			const GLuint groupsY = static_cast<GLuint>((tileEndY - y + localSize - 1) / localSize);
			for (int x = x0; x < x1; x += tileSize) {
				const int tileEndX = std::min(x + tileSize, x1);
				const GLuint groupsX = static_cast<GLuint>((tileEndX - x + localSize - 1) / localSize);
				shader.SetUniform2i("tileOrigin", x, y);
				glDispatchCompute(groupsX, groupsY, 1);
				if (multiTile) {
					//Lets the driver submit each part separately
					glFlush();
				}
			}
		}
		//Makes the result visible to sampling in shaders and to reading the texture back
		glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
		shader.Unbind();
	}

	//Runs the bound shader over the whole map in parts
	void DispatchTiles(Shader& shader, int width, int height)
	{
		DispatchRect(shader, 0, 0, width, height);
	}

	//Sets the uniforms shared by the generating shaders; the shader must be bound
	void SetMapUniforms(Shader& shader, const MapArea& area, const TextureClass& target)
	{
		glm::ivec2 islandSize = area.islandSize;
		if (islandSize.x <= 0 || islandSize.y <= 0) {
			islandSize = glm::ivec2(target.GetWidth(), target.GetHeight());
		}
		shader.SetUniform2i("mapSize", target.GetWidth(), target.GetHeight());
		shader.SetUniform2f("origin", area.origin.x, area.origin.y);
		shader.SetUniform1f("sampleStep", area.step);
		shader.SetUniform2i("islandSize", islandSize.x, islandSize.y);
	}

	//Values of RIVERS_* in common/rivers.glsl
	enum RiverMethod { RIVERS_NONE = 0, RIVERS_REGION = 1, RIVERS_NOISE = 2 };

	//Sets the uniforms of common/rivers.glsl and binds the river maps; the shader must be bound. Always called, since the program
	//keeps uniforms between dispatches
	//@param rivers - nullptr = no rivers
	//@param materialCount, fallbackMaterial - GpuHeightGenerator::SetMaterials (the bed material past the list is drawn as the fallback)
	void SetRiverUniforms(Shader& shader, const RiverInput* rivers, float waterHeight, int materialCount, int fallbackMaterial)
	{
		int method = RIVERS_NONE;
		if (rivers && rivers->config.method == rivers::Method::NOISE) {
			method = RIVERS_NOISE;
		}
		else if (rivers && rivers->config.method == rivers::Method::REGION && rivers->map && rivers->map->Ready()) {
			method = RIVERS_REGION;
		}
		shader.SetUniform1i("riverMethod", method);
		if (method == RIVERS_NONE) {
			return;
		}
		const rivers::RiverConfig& c = rivers->config;
		shader.SetUniform1f("waterHeight", waterHeight);
		shader.SetUniform3fv("riverShape", glm::vec3(c.bankWidth, c.bankSlope, c.depthPerWidth));
		shader.SetUniform2f("riverClimate", c.humidity, c.humidityRange);
		shader.SetUniform1i("riverBedMaterial", materialsets::Resolve(c.bedMaterial, materialCount, fallbackMaterial));
		if (method == RIVERS_REGION) {
			const RiverMap& map = *rivers->map;
			shader.SetUniform4f("riverRegion", map.Origin().x, map.Origin().y, map.CellSize(), c.borderFade);
			map.Bind();
		}
		else {
			shader.SetUniform4f("riverNoise", c.noiseScale, c.noiseHalfWidth, c.maxElevation, c.noiseWarp);
		}
	}

	//Sets the uniforms of the terrain method and of common/biomes.glsl; the shader must be bound
	void SetWorldUniforms(Shader& shader, int mode, const TerrainConfig& terrain, const BiomeConfig& biomes)
	{
		shader.SetUniform1i("mode", mode);
		shader.SetUniform3fv("layered", glm::vec3(terrain.seaLevel, terrain.coastWidth, terrain.mountainShare));
		shader.SetUniform1i("biomeCount", static_cast<int>(biomes.table.size()));
		shader.SetUniform1f("waterHeight", terrain.WaterHeight());
		shader.SetUniform3fv("climate", glm::vec3(biomes.climate.lapseRate, biomes.climate.coastHumidity, biomes.climate.coastRange));
	}
}

struct GpuHeightGenerator::Cache {
	GpuWorldInput worldInput{};
	bool worldUploaded = false;
	std::optional<noise::NoiseConfigParameters> noises[5];
	std::optional<int> detailSeed;
	std::optional<int> riverSeed;
	std::optional<SplinePoints> splines[3];
	std::optional<NestedTerrain> nested;
	std::vector<GpuBiomeEntry> biomes;
	size_t biomeBufferCapacity = 0;

	bool UpdateNoiseSlot(int slot, const noise::NoiseConfigParameters& n)
	{
		if (noises[slot] && EqualNoise(*noises[slot], n)) {
			return false;
		}
		SetNoise(worldInput.noises, worldInput.permutations, slot, n);
		noises[slot] = n;
		return true;
	}

	bool UpdatePermutationSlot(int index, std::optional<int>& cachedSeed, int seed)
	{
		if (cachedSeed && *cachedSeed == seed) {
			return false;
		}
		SetPermutation(worldInput.permutations, index, seed);
		cachedSeed = seed;
		return true;
	}

	int UpdateTerrainSplines(const TerrainConfig& config, bool& dirty)
	{
		if (config.method == EvaluationMethod::LINEAR_COMBINE) {
			return MODE_LINEAR;
		}
		if (config.method == EvaluationMethod::NESTED) {
			if (!nested || !EqualNestedTerrain(*nested, config.nested)) {
				SetNestedCurves(worldInput, config);
				nested = config.nested;
				dirty = true;
			}
			return MODE_NESTED;
		}
		const WorldGenParameter components[] = { WorldGenParameter::CONTINENTALNESS, WorldGenParameter::MOUNTAINOUSNESS, WorldGenParameter::WEIRDNESS };
		for (int i = 0; i < 3; i++) {
			const SplinePoints& sp = config.MethodSpline(components[i]);
			if (!splines[i] || !EqualSpline(*splines[i], sp)) {
				const std::vector<float> samples = SampleSpline(sp, splineSamples);
				std::copy(samples.begin(), samples.end(), worldInput.splines + i * splineSamples);
				splines[i] = sp;
				dirty = true;
			}
		}
		return config.method == EvaluationMethod::LAYERED ? MODE_LAYERED : MODE_SPLINE;
	}

	void FlushWorldInput(unsigned int buffer, bool dirty)
	{
		if (dirty || !worldUploaded) {
			glNamedBufferSubData(buffer, 0, sizeof(GpuWorldInput), &worldInput);
			worldUploaded = true;
		}
	}
};

void GpuHeightGenerator::UploadBiomeTable(const BiomeConfig& biomes)
{
	std::vector<GpuBiomeEntry> entries;
	entries.reserve(biomes.table.size());
	for (const biome::Biome& b : biomes.table) {
		GpuBiomeEntry& e = entries.emplace_back();
		for (int i = 0; i < biome::PARAMETER_COUNT; i++) {
			e.ranges[i * 2] = b.ranges[i].min;
			e.ranges[i * 2 + 1] = b.ranges[i].max;
		}
		e.r = b.color.r;
		e.g = b.color.g;
		e.b = b.color.b;
		e.amplitude = b.terrain.amplitude;
		e.offset = b.terrain.offset;
		e.detailAmplitude = b.terrain.detailAmplitude;
		e.detailSize = b.terrain.detailSize;
		e.detailRidge = b.terrain.detailRidge ? 1 : 0;
		//Layers normalized here, so the shader adds them as they are (biome::MixMaterials normalizes them the same way)
		float layerSum = 0.0f;
		for (const biome::MaterialLayer& layer : b.materials) {
			layerSum += layer.weight;
		}
		for (int l = 0; l < biome::materialLayers; l++) {
			e.materials[l] = materialsets::Resolve(std::max(0, b.materials[l].material), materialCount, fallbackMaterial);
			e.materialWeights[l] = layerSum > 0.0f ? b.materials[l].weight / layerSum : 0.0f;
		}
	}
	if (cache->biomeBufferCapacity > 0 && entries.size() == cache->biomes.size()
		&& (entries.empty() || std::memcmp(entries.data(), cache->biomes.data(), entries.size() * sizeof(GpuBiomeEntry)) == 0)) {
		return;
	}
	const size_t bytes = std::max<size_t>(entries.size() * sizeof(GpuBiomeEntry), sizeof(GpuBiomeEntry));
	if (bytes > cache->biomeBufferCapacity) {
		glNamedBufferData(biomeTable, static_cast<GLsizeiptr>(bytes), nullptr, GL_DYNAMIC_DRAW);
		cache->biomeBufferCapacity = bytes;
	}
	if (!entries.empty()) {
		glNamedBufferSubData(biomeTable, 0, static_cast<GLsizeiptr>(entries.size() * sizeof(GpuBiomeEntry)), entries.data());
	}
	cache->biomes = std::move(entries);
}

void GpuHeightGenerator::RunHeightShader(int mode, bool modify, const MapArea& area, TextureClass& target, const RiverInput* rivers, float waterHeight)
{
	Shader& shader = *heightShader;
	shader.Bind();
	shader.SetUniform1i("mode", mode);
	shader.SetUniform1i("modifyTerrain", modify ? 1 : 0);
	SetRiverUniforms(shader, mode == MODE_NOISE ? nullptr : rivers, waterHeight, materialCount, fallbackMaterial);
	SetMapUniforms(shader, area, target);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::worldInput, worldInput);
	if (modify) {
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::biomeTable, biomeTable);
	}
	target.BindImage(0, GL_WRITE_ONLY);
	DispatchTiles(shader, target.GetWidth(), target.GetHeight());
}

GpuHeightGenerator::GpuHeightGenerator() : cache(std::make_unique<Cache>())
{
}

GpuHeightGenerator::~GpuHeightGenerator()
{
	const unsigned int buffers[] = { worldInput, biomeTable, classMaskBuffer };
	glDeleteBuffers(3, buffers);
}

bool GpuHeightGenerator::Initialize()
{
	heightShader = Shader::Compute("res/shaders/ComputeShaders/height_compute.shader");
	biomeShader = Shader::Compute("res/shaders/ComputeShaders/biome_compute.shader");
	mapBiomeShader = Shader::Compute("res/shaders/ComputeShaders/map_biome_compute.shader");
	if (!heightShader->IsValid() || !biomeShader->IsValid() || !mapBiomeShader->IsValid()) {
		std::cout << "[ERROR] GpuHeightGenerator: a compute shader could not be built" << std::endl;
		return false;
	}
	//One input buffer for both shaders; updating it after a dispatch waits for the dispatch (GL orders buffer updates)
	glCreateBuffers(1, &worldInput);
	glNamedBufferStorage(worldInput, sizeof(GpuWorldInput), nullptr, GL_DYNAMIC_STORAGE_BIT);
	glCreateBuffers(1, &biomeTable);
	noPaint = std::make_unique<TextureClass>(1, 1, GL_RG8UI);
	const unsigned char unpainted[2] = { 0, 0 };
	noPaint->UploadRegion(0, 0, 1, 1, 1, unpainted, GL_RG_INTEGER, GL_UNSIGNED_BYTE);
	noClasses = std::make_unique<TextureClass>(1, 1, GL_R8UI);
	const unsigned char noClass = 0;
	noClasses->UploadRegion(0, 0, 1, 1, 1, &noClass, GL_RED_INTEGER, GL_UNSIGNED_BYTE);
	glCreateBuffers(1, &classMaskBuffer);
	glNamedBufferStorage(classMaskBuffer, 256 * 2 * sizeof(uint32_t), nullptr, GL_DYNAMIC_STORAGE_BIT);
	timer = std::make_unique<GpuQuery>(GL_TIME_ELAPSED);
	return true;
}

void GpuHeightGenerator::ReloadShaders()
{
	heightShader->Reload();
	biomeShader->Reload();
	mapBiomeShader->Reload();
}

void GpuHeightGenerator::PollMeasure(double& ms)
{
	GLuint64 nanoseconds = 0;
	if (timer->Poll(nanoseconds)) {
		ms = static_cast<double>(nanoseconds) / 1e6;
	}
}

void GpuHeightGenerator::GenerateNoise(const noise::NoiseConfigParameters& config, const MapArea& area, TextureClass& target)
{
	const bool dirty = cache->UpdateNoiseSlot(0, config);
	cache->FlushWorldInput(worldInput, dirty);
	RunHeightShader(MODE_NOISE, false, area, target);
}

void GpuHeightGenerator::GenerateTerrain(const TerrainConfig& config, const MapArea& area, TextureClass& target, const BiomeConfig* biomes,
	const RiverInput* rivers)
{
	const bool modify = biomes && biomes->modifyTerrain;
	bool dirty = cache->UpdateNoiseSlot(0, config.continentalness);
	dirty |= cache->UpdateNoiseSlot(1, config.mountainousness);
	dirty |= cache->UpdateNoiseSlot(2, config.weirdness);
	if (modify) {
		dirty |= cache->UpdateNoiseSlot(3, biomes->temperature);
		dirty |= cache->UpdateNoiseSlot(4, biomes->humidity);
		dirty |= cache->UpdatePermutationSlot(detailTable, cache->detailSeed, biomes->detailSeed);
	}
	if (rivers && rivers->config.method == rivers::Method::NOISE) {
		dirty |= cache->UpdatePermutationSlot(riverTable, cache->riverSeed, rivers->config.noiseSeed);
	}
	const int mode = cache->UpdateTerrainSplines(config, dirty);
	cache->FlushWorldInput(worldInput, dirty);
	heightShader->Bind();
	heightShader->SetUniform3fv("layered", glm::vec3(config.seaLevel, config.coastWidth, config.mountainShare));
	if (modify) {
		UploadBiomeTable(*biomes);
		SetWorldUniforms(*heightShader, mode, config, *biomes);
		//Only the height shader uses it
		heightShader->SetUniform1f("terrainBlendWidth", biomes->terrainBlendWidth);
	}
	RunHeightShader(mode, modify, area, target, rivers, config.WaterHeight());
}

HeightField GpuHeightGenerator::SampleTerrain(const TerrainConfig& config, glm::vec2 center, int size, float step, glm::ivec2 islandSize,
	const BiomeConfig* biomes)
{
	TextureClass target(size, size, GL_R32F);
	const MapArea area{ center - glm::vec2(static_cast<float>(size) * step * 0.5f), step, islandSize };
	GenerateTerrain(config, area, target, biomes);
	HeightField map(size, size);
	target.Read(GL_RED, GL_FLOAT, static_cast<int>(map.Size() * sizeof(float)), map.Data());
	return map;
}

void GpuHeightGenerator::StartSampleTerrain(const TerrainConfig& config, glm::vec2 center, int size, float step, glm::ivec2 islandSize,
	const BiomeConfig* biomes, AsyncRead& read)
{
	//GL keeps the texture until the copy into the read's buffer is done
	TextureClass target(size, size, GL_R32F);
	const MapArea area{ center - glm::vec2(static_cast<float>(size) * step * 0.5f), step, islandSize };
	GenerateTerrain(config, area, target, biomes);
	read.StartTexture(target, GL_RED, GL_FLOAT, static_cast<size_t>(size) * size * sizeof(float));
}

void GpuHeightGenerator::GenerateBiomes(const BiomeConfig& biomes, const TerrainConfig& terrain, const MapArea& area, TextureClass& colors, TextureClass& ids,
	TextureClass* splat, const RiverInput* rivers)
{
	RunBiomeShader(biomes, terrain, area, colors, ids, splat, nullptr, rivers);
}

void GpuHeightGenerator::GenerateWorld(const TerrainConfig& terrain, const BiomeConfig& biomes, const MapArea& area, TextureClass& height,
	TextureClass& colors, TextureClass& ids, TextureClass* splat, const RiverInput* rivers)
{
	RunBiomeShader(biomes, terrain, area, colors, ids, splat, &height, rivers);
}

void GpuHeightGenerator::GenerateMapBiomes(const mapbiomes::Settings& settings, std::optional<float> seaLevelMetres, const MapBiomeInput& input,
	TextureClass& colors, TextureClass& ids, TextureClass* splat)
{
	const BiomeConfig& biomes = settings.config;
	//Only the noises of temperature and humidity and the table of the material patches are read
	bool dirty = cache->UpdateNoiseSlot(3, biomes.temperature);
	dirty |= cache->UpdateNoiseSlot(4, biomes.humidity);
	dirty |= cache->UpdatePermutationSlot(detailTable, cache->detailSeed, biomes.detailSeed);
	cache->FlushWorldInput(worldInput, dirty);
	UploadBiomeTable(biomes);

	Shader& shader = *mapBiomeShader;
	shader.Bind();
	shader.SetUniform1i("biomeCount", static_cast<int>(biomes.table.size()));
	shader.SetUniform1f("waterHeight", mapbiomes::WaterHeight(settings, seaLevelMetres));
	shader.SetUniform3fv("climate", glm::vec3(biomes.climate.lapseRate, biomes.climate.coastHumidity, biomes.climate.coastRange));
	shader.SetUniform1f("blendWidth", biomes.blendWidth);
	shader.SetUniform1f("metresPerUnit", input.metresPerUnit);
	shader.SetUniform1i("hasSea", seaLevelMetres ? 1 : 0);
	shader.SetUniform1f("seaLevel", seaLevelMetres.value_or(0.0f));
	shader.SetUniform1f("heightUnit", settings.heightUnitMetres);
	shader.SetUniform1f("baseMetres", settings.baseMetres);
	shader.SetUniform2f("positionOrigin", settings.climateOrigin.x, settings.climateOrigin.y);
	shader.SetUniform2f("texelMetres", input.texelMetres.x, input.texelMetres.y);
	shader.SetUniform2f("patchOrigin", settings.climateOrigin.x / input.texelMetres.x, settings.climateOrigin.y / input.texelMetres.y);
	shader.SetUniform2i("mapSize", colors.GetWidth(), colors.GetHeight());
	shader.SetUniform2i("islandSize", colors.GetWidth(), colors.GetHeight());
	//Painted biomes; without them every slot is automatic
	std::array<int, 256> paintBiomes;
	paintBiomes.fill(-1);
	if (input.paint) {
		paintBiomes = input.paintBiomes;
	}
	shader.SetUniform1iv("paintBiomes", static_cast<int>(paintBiomes.size()), paintBiomes.data());
	(input.paint ? *input.paint : *noPaint).BindImage(5, GL_READ_ONLY);
	//Land cover: the class of each texel and the allowed biomes of each class; without it every mask is 0 (all biomes)
	std::array<uint32_t, 512> masks{};
	if (input.classes) {
		for (int code = 0; code < 256; code++) {
			masks[code * 2] = static_cast<uint32_t>(input.classMasks[code]);
			masks[code * 2 + 1] = static_cast<uint32_t>(input.classMasks[code] >> 32);
		}
	}
	glNamedBufferSubData(classMaskBuffer, 0, sizeof(masks), masks.data());
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::classMasks, classMaskBuffer);
	(input.classes ? *input.classes : *noClasses).BindImage(6, GL_READ_ONLY);
	//Only the rectangle (the region of a brush), clipped to the map
	int x0 = 0, y0 = 0, x1 = colors.GetWidth(), y1 = colors.GetHeight();
	if (input.region.z >= 0) {
		x0 = std::clamp(input.region.x, 0, x1);
		y0 = std::clamp(input.region.y, 0, y1);
		x1 = std::clamp(input.region.x + input.region.z, x0, x1);
		y1 = std::clamp(input.region.y + input.region.w, y0, y1);
	}
	shader.SetUniform2i("regionEnd", x1, y1);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::worldInput, worldInput);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::biomeTable, biomeTable);
	colors.BindImage(0, GL_WRITE_ONLY);
	ids.BindImage(1, GL_WRITE_ONLY);
	input.heights.BindImage(3, GL_READ_ONLY);
	input.climate.BindImage(4, GL_READ_ONLY);
	shader.SetUniform1i("writeSplat", splat ? 1 : 0);
	if (splat) {
		shader.SetUniform1f("materialBlendWidth", biomes.materialBlendWidth);
		shader.SetUniform1f("materialPatchiness", biomes.materialPatchiness);
		shader.SetUniform1f("materialPatchContrast", biomes.materialPatchContrast);
		shader.SetUniform1f("materialPatchSize", biomes.materialPatchSize);
		splat->BindImage(2, GL_WRITE_ONLY);
	}
	if (x0 >= x1 || y0 >= y1) {
		shader.Unbind();
		return;
	}
	DispatchRect(shader, x0, y0, x1, y1);
}

void GpuHeightGenerator::RunBiomeShader(const BiomeConfig& biomes, const TerrainConfig& terrain, const MapArea& area, TextureClass& colors, TextureClass& ids,
	TextureClass* splat, TextureClass* height, const RiverInput* rivers)
{
	bool dirty = cache->UpdateNoiseSlot(0, terrain.continentalness);
	dirty |= cache->UpdateNoiseSlot(1, terrain.mountainousness);
	dirty |= cache->UpdateNoiseSlot(2, terrain.weirdness);
	dirty |= cache->UpdateNoiseSlot(3, biomes.temperature);
	dirty |= cache->UpdateNoiseSlot(4, biomes.humidity);
	dirty |= cache->UpdatePermutationSlot(detailTable, cache->detailSeed, biomes.detailSeed);
	if (rivers && rivers->config.method == rivers::Method::NOISE) {
		dirty |= cache->UpdatePermutationSlot(riverTable, cache->riverSeed, rivers->config.noiseSeed);
	}
	const int mode = cache->UpdateTerrainSplines(terrain, dirty);
	cache->FlushWorldInput(worldInput, dirty);
	UploadBiomeTable(biomes);

	Shader& shader = *biomeShader;
	shader.Bind();
	SetWorldUniforms(shader, mode, terrain, biomes);
	SetRiverUniforms(shader, rivers, terrain.WaterHeight(), materialCount, fallbackMaterial);
	shader.SetUniform1f("blendWidth", biomes.blendWidth);
	SetMapUniforms(shader, area, colors);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::worldInput, worldInput);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding::ssbo::biomeTable, biomeTable);
	colors.BindImage(0, GL_WRITE_ONLY);
	ids.BindImage(1, GL_WRITE_ONLY);
	shader.SetUniform1i("writeSplat", splat ? 1 : 0);
	if (splat) {
		shader.SetUniform1f("materialBlendWidth", biomes.materialBlendWidth);
		shader.SetUniform1f("materialPatchiness", biomes.materialPatchiness);
		shader.SetUniform1f("materialPatchContrast", biomes.materialPatchContrast);
		shader.SetUniform1f("materialPatchSize", biomes.materialPatchSize);
		splat->BindImage(2, GL_WRITE_ONLY);
	}
	shader.SetUniform1i("writeHeight", height ? 1 : 0);
	if (height) {
		shader.SetUniform1i("modifyTerrain", biomes.modifyTerrain ? 1 : 0);
		shader.SetUniform1f("terrainBlendWidth", biomes.terrainBlendWidth);
		height->BindImage(3, GL_WRITE_ONLY);
	}
	DispatchTiles(shader, colors.GetWidth(), colors.GetHeight());
}
