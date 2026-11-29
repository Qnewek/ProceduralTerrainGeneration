#include "doctest/doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <set>
#include <tuple>
#include <vector>

#include "Biome.h"
#include "VegetationPlacement.h"

using namespace vegetation;

namespace {
	constexpr int chunkTexels = 128;
	constexpr int mapSize = chunkTexels + 3;

	//Maps of the chunk starting at chunkTexel, with one texel of apron as ChunkWorld has them
	struct TestMaps {
		std::vector<float> height;
		std::vector<glm::vec4> surface;
		std::vector<int> ids;
		ChunkMaps maps;

		TestMaps(glm::ivec2 chunkTexel, const std::function<float(glm::vec2)>& heightAt, glm::vec2 gradient, int id)
		{
			height.resize(mapSize * mapSize);
			surface.resize(mapSize * mapSize, glm::vec4(gradient, 0.0f, 0.0f));
			ids.resize(mapSize * mapSize, id);
			maps.size = mapSize;
			maps.firstTexel = chunkTexel - 1;
			for (int y = 0; y < mapSize; y++) {
				for (int x = 0; x < mapSize; x++) {
					height[y * mapSize + x] = heightAt(maps.firstTexel + glm::vec2(x, y));
				}
			}
			maps.height = height.data();
			maps.surface = surface.data();
			maps.ids = ids.data();
		}
	};

	PlacementSettings Settings(glm::ivec2 chunkTexel)
	{
		PlacementSettings s;
		s.chunkTexel = chunkTexel;
		s.chunkTexels = chunkTexels;
		s.mapOrigin = glm::vec2(0.0f);
		s.worldUnitsPerTexel = 4.0f;
		s.heightScale = 1024.0f;
		s.waterHeight = 0.1f;
		s.seed = 7;
		return s;
	}

	const std::vector<ModelInfo> models{ { "Tree", 3, Layer::TREES }, { "Bush", 1, Layer::SHRUBS }, { "Stone", 2, Layer::ROCKS },
		{ "Loading", 0, Layer::ROCKS } };

	const biome::Range anywhere{ -1.0f, 1.0f };

	//Plants of one biome: a tree of this density, a bush, a stone, a model still loading and a model that does not exist
	std::vector<std::vector<biome::Plant>> Plants(float treeDensity)
	{
		return { {
			{ "Tree", treeDensity, 1.0f, 2.0f, 30.0f, anywhere, 1.0f },
			{ "Bush", 0.2f, 1.0f, 1.0f, 40.0f, anywhere, 1.0f },
			{ "Stone", 0.2f, 2.0f, 3.0f, 70.0f, anywhere, 0.0f },
			{ "Loading", 0.5f, 1.0f, 1.0f, 70.0f, anywhere, 0.0f },
			{ "Unknown", 1.0f, 1.0f, 1.0f, 90.0f, anywhere, 0.0f },
		} };
	}

	float Flat(glm::vec2) { return 0.5f; }

	int CountLayer(const std::vector<Instance>& instances, Layer layer)
	{
		return static_cast<int>(std::count_if(instances.begin(), instances.end(), [&](const Instance& i) { return i.layer == layer; }));
	}

	//FNV-1a 64 over every field of every instance (floats by their bits)
	uint64_t HashOf(const std::vector<Instance>& instances)
	{
		uint64_t h = 0xcbf29ce484222325ULL;
		auto add = [&h](uint32_t v) {
			for (int b = 0; b < 4; b++) {
				h ^= (v >> (8 * b)) & 0xFFu;
				h *= 0x100000001b3ULL;
			}
		};
		auto bits = [](float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; };
		for (const Instance& i : instances) {
			add(bits(i.position.x));
			add(bits(i.position.y));
			add(bits(i.position.z));
			add(bits(i.scale));
			add(bits(i.yaw));
			add(static_cast<uint32_t>(i.model));
			add(static_cast<uint32_t>(i.variant));
			add(static_cast<uint32_t>(i.layer));
		}
		return h;
	}

	float Wavy(glm::vec2 p) { return 0.5f + 0.01f * std::sin(p.x * 0.05f) * std::cos(p.y * 0.07f); }
}

TEST_CASE("SortIntoSquares orders the instances by squares, rows first, keeping their order inside one")
{
	auto at = [](float x, float z, int model) {
		vegetation::Instance in;
		in.position = glm::vec3(x, 0.0f, z);
		in.model = model;
		return in;
	};
	std::vector<vegetation::Instance> instances = { at(150.0f, 10.0f, 0), at(10.0f, 150.0f, 1), at(-5.0f, 10.0f, 2), at(20.0f, 30.0f, 3),
		at(10.0f, 20.0f, 4) };
	vegetation::SortIntoSquares(instances, 100.0f);
	std::vector<int> order;
	for (const vegetation::Instance& in : instances) {
		order.push_back(in.model);
	}
	//Row z 0: squares x -1 (2), 0 (3, 4), 1 (0); row z 1: square x 0 (1)
	CHECK(order == std::vector<int>{ 2, 3, 4, 0, 1 });
}

TEST_CASE("PlaceChunk: pinned output at step 1 and 2")
{
	//The output of the placement before cells were measured in metres: TerrainGen must keep its plants bit for bit
	std::vector<Instance> fine;
	PlaceChunk(TestMaps(glm::ivec2(256, -128), Wavy, glm::vec2(0.0003f, 0.0f), 0).maps, Plants(0.5f), models, Settings(glm::ivec2(256, -128)), fine);
	REQUIRE(!fine.empty());
	CHECK(fine.size() == 479);
	CHECK(HashOf(fine) == 16045411382805590011ULL);

	const glm::ivec2 origin(256, -512);
	TestMaps coarse(origin, Wavy, glm::vec2(0.0003f, 0.0f), 0);
	coarse.maps.step = 2;
	coarse.maps.firstTexel = origin - 2;
	PlacementSettings s = Settings(origin);
	s.chunkTexels = 2 * chunkTexels;
	std::vector<Instance> far;
	PlaceChunk(coarse.maps, Plants(0.5f), models, s, far);
	REQUIRE(!far.empty());
	CHECK(far.size() == 1679);
	CHECK(HashOf(far) == 2292678894679707513ULL);
}

TEST_CASE("PlaceChunk: on a slope a model sinks by its sink per slope times its scale and the gradient, the rest unchanged")
{
	//Gradient 0.0005 height per world unit = slope 0.512 at heightScale 1024 (27 degrees, under the 30 of the tree)
	const glm::vec2 gradient(0.0003f, 0.0004f);
	const TestMaps maps(glm::ivec2(256, -128), Flat, gradient, 0);
	std::vector<ModelInfo> sinking = models;
	sinking[0].sinkPerSlope = { 0.5f, 1.0f, 2.0f };
	sinking[2].sinkPerSlope = { 0.25f };	//one value for two variants: the second one does not sink
	std::vector<Instance> plain, sunk;
	PlaceChunk(maps.maps, Plants(0.5f), models, Settings(glm::ivec2(256, -128)), plain);
	PlaceChunk(maps.maps, Plants(0.5f), sinking, Settings(glm::ivec2(256, -128)), sunk);
	REQUIRE(!plain.empty());
	REQUIRE(plain.size() == sunk.size());
	int lowered = 0;
	for (size_t i = 0; i < plain.size(); i++) {
		const Instance& a = plain[i];
		const Instance& b = sunk[i];
		CHECK(a.position.y == 0.5f);
		CHECK(b.position.x == a.position.x);
		CHECK(b.position.z == a.position.z);
		CHECK(b.model == a.model);
		CHECK(b.variant == a.variant);
		CHECK(b.scale == a.scale);
		const std::vector<float>& sink = sinking[a.model].sinkPerSlope;
		const float metres = a.variant < static_cast<int>(sink.size()) ? sink[a.variant] : 0.0f;
		CHECK(b.position.y == doctest::Approx(a.position.y - metres * a.scale * glm::length(gradient)));
		lowered += b.position.y < a.position.y;
	}
	CHECK(lowered > 0);

	//A gradient per metre (slopes from a map in metres) stands for 4 times the slope of the same numbers per world unit
	PlacementSettings perMetre = Settings(glm::ivec2(256, -128));
	perMetre.gradientUnitsPerMetre = 1.0f;
	std::vector<Instance> metres;
	PlaceChunk(maps.maps, Plants(0.5f), sinking, perMetre, metres);
	REQUIRE(metres.size() == sunk.size());
	for (size_t i = 0; i < metres.size(); i++) {
		CHECK(0.5f - metres[i].position.y == doctest::Approx((0.5f - sunk[i].position.y) / unitsPerMetre));
	}
}

TEST_CASE("LayerOfKind: tree, shrub and rock; other kinds are shrubs")
{
	CHECK(LayerOfKind("tree") == Layer::TREES);
	CHECK(LayerOfKind("shrub") == Layer::SHRUBS);
	CHECK(LayerOfKind("rock") == Layer::ROCKS);
	CHECK(LayerOfKind("flower") == Layer::SHRUBS);
}

TEST_CASE("PlaceChunk: deterministic, inside its chunk, models and variants valid")
{
	const auto rulesOfBiome = Plants(0.5f);
	const TestMaps maps(glm::ivec2(256, -128), Flat, glm::vec2(0.0f), 0);
	std::vector<Instance> first, second;
	PlaceChunk(maps.maps, rulesOfBiome, models, Settings(glm::ivec2(256, -128)), first);
	PlaceChunk(maps.maps, rulesOfBiome, models, Settings(glm::ivec2(256, -128)), second);
	REQUIRE(!first.empty());
	REQUIRE(first.size() == second.size());
	int trees = 0;
	for (size_t i = 0; i < first.size(); i++) {
		const Instance& a = first[i];
		CHECK(a.position == second[i].position);
		CHECK(a.position.x >= 256.0f * 4.0f);
		CHECK(a.position.x < 384.0f * 4.0f);
		CHECK(a.position.z >= -128.0f * 4.0f);
		CHECK(a.position.z < 0.0f);
		CHECK(a.position.y == doctest::Approx(0.5f));
		REQUIRE(a.model >= 0);
		REQUIRE(a.model < 3);	//never the model without variants
		CHECK(a.variant < models[a.model].variants);
		CHECK(a.layer == models[a.model].layer);
		if (a.layer == Layer::TREES) {
			trees++;
			CHECK(a.model == 0);
			CHECK(a.scale >= unitsPerMetre * 1.0f);
			CHECK(a.scale <= unitsPerMetre * 2.0f);
		}
	}
	//256 tree cells at one half, times the clustering factor (0.15 to 1.85)
	CHECK(trees > 15);
	CHECK(trees < 240);
}

TEST_CASE("PlaceChunk: neighbouring chunks share no cell and repeat the same cells")
{
	const auto rulesOfBiome = Plants(0.6f);
	const auto wavy = [](glm::vec2 p) { return 0.5f + 0.01f * std::sin(p.x * 0.05f) * std::cos(p.y * 0.07f); };
	std::vector<Instance> left, right, again;
	PlaceChunk(TestMaps(glm::ivec2(0, 0), wavy, glm::vec2(0.0f), 0).maps, rulesOfBiome, models, Settings(glm::ivec2(0, 0)), left);
	PlaceChunk(TestMaps(glm::ivec2(128, 0), wavy, glm::vec2(0.0f), 0).maps, rulesOfBiome, models, Settings(glm::ivec2(128, 0)), right);
	std::set<std::pair<float, float>> positions;
	for (const Instance& i : left) {
		positions.insert({ i.position.x, i.position.z });
		CHECK(i.position.x < 512.0f);
	}
	for (const Instance& i : right) {
		CHECK(i.position.x >= 512.0f);
		CHECK(positions.count({ i.position.x, i.position.z }) == 0);
	}
	//Another seed moves everything
	PlacementSettings other = Settings(glm::ivec2(0, 0));
	other.seed = 8;
	PlaceChunk(TestMaps(glm::ivec2(0, 0), wavy, glm::vec2(0.0f), 0).maps, rulesOfBiome, models, other, again);
	REQUIRE(!again.empty());
	CHECK(again[0].position != left[0].position);
}

TEST_CASE("PlaceChunk: nothing under water, nothing beyond the slope of a plant, nothing without plants")
{
	const auto rules = Plants(0.8f);
	std::vector<Instance> out;
	PlaceChunk(TestMaps(glm::ivec2(0, 0), [](glm::vec2) { return 0.05f; }, glm::vec2(0.0f), 0).maps, rules, models, Settings(glm::ivec2(0, 0)), out);
	CHECK(out.empty());

	//Slope atan(0.001 * 1024) = 45.7 degrees: only the stones (70) stand
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.001f, 0.0f), 0).maps, rules, models, Settings(glm::ivec2(0, 0)), out);
	REQUIRE(!out.empty());
	for (const Instance& i : out) {
		CHECK(i.layer == Layer::ROCKS);
	}

	out.clear();
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0).maps, std::vector<std::vector<biome::Plant>>{ {} }, models, Settings(glm::ivec2(0, 0)), out);
	CHECK(out.empty());
	//A biome id beyond the table
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 3).maps, rules, models, Settings(glm::ivec2(0, 0)), out);
	CHECK(out.empty());

	PlacementSettings none = Settings(glm::ivec2(0, 0));
	none.density = 0.0f;
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0).maps, rules, models, none, out);
	CHECK(out.empty());
}

TEST_CASE("PlaceChunk: a plant grows only in its elevation range, and plants that cannot grow leave their share to the others")
{
	//Height 0.5 over water at 0.1: elevation (0.5 - 0.1) / 0.9 = 0.44
	//Both rocks; the first one would take every cell, but it grows only above this land
	std::vector<std::vector<biome::Plant>> plants{ {
		{ "Loading", 1.0f, 1.0f, 1.0f, 90.0f, biome::Range{ 0.6f, 1.0f }, 0.0f },
		{ "Stone", 0.5f, 1.0f, 1.0f, 90.0f, biome::Range{ 0.4f, 0.5f }, 0.0f },
	} };
	std::vector<Instance> out;
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0).maps, plants, models, Settings(glm::ivec2(0, 0)), out);
	//256 stone cells at one half
	const int stones = CountLayer(out, Layer::ROCKS);
	CHECK(stones > 96);
	CHECK(stones < 160);

	//The stone below its range too: nothing
	plants[0][1].elevation = biome::Range{ 0.5f, 1.0f };
	out.clear();
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0).maps, plants, models, Settings(glm::ivec2(0, 0)), out);
	CHECK(out.empty());
}

TEST_CASE("PlaceChunk: without clustering a plant fills its density evenly; a model still loading keeps its cells empty")
{
	//Densities 0.25 + 0.25: the loading model takes its quarter of the cells without placing anything there
	const std::vector<std::vector<biome::Plant>> withLoading{ {
		{ "Loading", 0.25f, 1.0f, 1.0f, 90.0f, anywhere, 0.0f },
		{ "Stone", 0.25f, 1.0f, 1.0f, 90.0f, anywhere, 0.0f },
	} };
	const std::vector<std::vector<biome::Plant>> stoneOnly{ { { "Stone", 0.25f, 1.0f, 1.0f, 90.0f, anywhere, 0.0f } } };
	std::vector<Instance> loading, alone;
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0).maps, withLoading, models, Settings(glm::ivec2(0, 0)), loading);
	PlaceChunk(TestMaps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0).maps, stoneOnly, models, Settings(glm::ivec2(0, 0)), alone);
	//256 cells at a quarter each time, but in other cells: the stones moved behind the loading model
	CHECK(CountLayer(loading, Layer::ROCKS) > 40);
	CHECK(CountLayer(loading, Layer::ROCKS) < 90);
	CHECK(CountLayer(alone, Layer::ROCKS) > 40);
	CHECK(CountLayer(alone, Layer::ROCKS) < 90);
	for (const Instance& i : loading) {
		CHECK(i.model == 2);
	}
}

TEST_CASE("PlantCluster: clustering 0 is 1 everywhere, 1 is the cluster factor")
{
	CHECK(PlantCluster(1.7f, 0.0f) == 1.0f);
	CHECK(PlantCluster(1.7f, 1.0f) == doctest::Approx(1.7f));
	CHECK(PlantCluster(0.2f, 0.5f) == doctest::Approx(0.6f));
}

TEST_CASE("ClusterFactor stays in its range and averages about 1")
{
	double sum = 0.0;
	int count = 0;
	for (int y = 0; y < 200; y++) {
		for (int x = 0; x < 200; x++) {
			const float f = ClusterFactor(glm::vec2(x * 7.3f, y * 5.1f), 3);
			CHECK(f >= 0.15f);
			CHECK(f <= 1.85f);
			sum += f;
			count++;
		}
	}
	CHECK(sum / count == doctest::Approx(1.0).epsilon(0.1));
}

TEST_CASE("Default plants: land biomes have them, the sea has none, densities of a biome sum to at most 1, valid ranges")
{
	const std::vector<biome::Biome> table = biome::DefaultBiomes();
	for (const biome::Biome& b : table) {
		CAPTURE(b.name);
		CHECK(b.plants == biome::DefaultPlants(b.name));
		CHECK(b.plants.size() <= biome::maxPlants);
		//Sum over all layers, so each layer sums to at most 1 as well
		float sum = 0.0f;
		for (const biome::Plant& p : b.plants) {
			sum += p.density;
			CHECK(p.density > 0.0f);
			CHECK(p.minScale > 0.0f);
			CHECK(p.minScale <= p.maxScale);
			CHECK(p.clustering >= 0.0f);
			CHECK(p.clustering <= 1.0f);
		}
		CHECK(sum <= 1.0f);
		const bool underwater = b.ranges[biome::ELEVATION].max <= 0.0f;
		CHECK(b.plants.empty() == underwater);
	}
	CHECK(biome::DefaultPlants("No such biome").empty());
}

TEST_CASE("PlaceChunk: a coarse chunk places the same trees as the fine chunks it covers, and only the layers of the mask")
{
	//Level 1: a chunk of 256 texels sampled every 2nd texel, over the four fine chunks of 128 texels
	const glm::ivec2 origin(256, -512);
	std::vector<Instance> fine;
	for (int y = 0; y < 2; y++) {
		for (int x = 0; x < 2; x++) {
			const glm::ivec2 chunk = origin + glm::ivec2(x, y) * chunkTexels;
			const TestMaps maps(chunk, Flat, glm::vec2(0.0f), 0);
			PlacementSettings s = Settings(chunk);
			s.layerMask = 1u << static_cast<int>(Layer::TREES);
			PlaceChunk(maps.maps, Plants(0.5f), models, s, fine);
		}
	}
	TestMaps coarse(origin, Flat, glm::vec2(0.0f), 0);
	coarse.maps.step = 2;
	coarse.maps.firstTexel = origin - 2;
	PlacementSettings s = Settings(origin);
	s.chunkTexels = 2 * chunkTexels;
	s.layerMask = 1u << static_cast<int>(Layer::TREES);
	std::vector<Instance> far;
	PlaceChunk(coarse.maps, Plants(0.5f), models, s, far);

	REQUIRE(!fine.empty());
	CHECK(CountLayer(fine, Layer::SHRUBS) == 0);
	CHECK(CountLayer(fine, Layer::ROCKS) == 0);
	REQUIRE(far.size() == fine.size());
	auto key = [](const Instance& i) { return std::make_pair(i.position.x, i.position.z); };
	std::set<std::pair<float, float>> a, b;
	for (const Instance& i : fine) {
		a.insert(key(i));
	}
	for (const Instance& i : far) {
		b.insert(key(i));
	}
	CHECK(a == b);
}

TEST_CASE("PlaceChunk: prepared plants give the same as the plain call")
{
	const auto plants = Plants(0.5f);
	const TestMaps maps(glm::ivec2(0, 128), Wavy, glm::vec2(0.0f), 0);
	std::vector<Instance> prepared, plain;
	PlaceChunk(maps.maps, PreparePlants(plants, models), models, Settings(glm::ivec2(0, 128)), prepared);
	PlaceChunk(maps.maps, plants, models, Settings(glm::ivec2(0, 128)), plain);
	REQUIRE(!plain.empty());
	CHECK(HashOf(prepared) == HashOf(plain));
}

TEST_CASE("PreparePlants: a plant of a missing model resolves to the model standing in for it")
{
	std::vector<ModelInfo> standIn{ { "Low tree", 2, Layer::TREES } };
	standIn[0].aliases = { "Fir" };
	const std::vector<std::vector<biome::Plant>> plants = { { { "Fir", 0.5f, 1.0f, 1.0f, 30.0f, anywhere, 0.0f } } };
	const PreparedPlants prepared = PreparePlants(plants, standIn);
	REQUIRE(prepared.size() == 1);
	const std::vector<ResolvedPlant>& trees = prepared[0][static_cast<int>(Layer::TREES)];
	REQUIRE(trees.size() == 1);
	CHECK(trees[0].model == 0);
	CHECK(trees[0].plant->model == "Fir");
}

TEST_CASE("PreparePlants: a real name wins over an alias")
{
	std::vector<ModelInfo> list{ { "Fir", 1, Layer::TREES }, { "Low tree", 2, Layer::TREES } };
	list[1].aliases = { "Fir" };
	const std::vector<std::vector<biome::Plant>> plants = { { { "Fir", 0.5f, 1.0f, 1.0f, 30.0f, anywhere, 0.0f } } };
	const PreparedPlants prepared = PreparePlants(plants, list);
	const std::vector<ResolvedPlant>& trees = prepared[0][static_cast<int>(Layer::TREES)];
	REQUIRE(trees.size() == 1);
	CHECK(trees[0].model == 0);
}

TEST_CASE("PlaceChunk with a stand-in places the stand-in's model and variants")
{
	std::vector<ModelInfo> list{ { "Stone", 2, Layer::ROCKS }, { "Low tree", 3, Layer::TREES } };
	list[1].aliases = { "Fir" };
	const std::vector<std::vector<biome::Plant>> plants = { { { "Fir", 0.8f, 1.0f, 1.0f, 30.0f, anywhere, 0.0f } } };
	TestMaps maps(glm::ivec2(0), Flat, glm::vec2(0.0f), 0);
	std::vector<Instance> placed;
	PlaceChunk(maps.maps, plants, list, Settings(glm::ivec2(0)), placed);
	REQUIRE_FALSE(placed.empty());
	for (const Instance& i : placed) {
		CHECK(i.model == 1);
		CHECK(i.variant >= 0);
		CHECK(i.variant < 3);
		CHECK(i.layer == Layer::TREES);
	}
}

TEST_CASE("PlaceChunk: a fractional step samples the maps in metres")
{
	//Height rises 0.001 per metre along x: bilinear sampling gives it exactly at any step
	const auto heightAt = [](glm::vec2 metres) { return 0.2f + 0.001f * metres.x; };
	constexpr int size = 12;
	std::vector<float> height(size * size);
	std::vector<glm::vec4> surface(height.size(), glm::vec4(0.0f));
	std::vector<int> ids(height.size(), 0);
	ChunkMaps maps;
	maps.size = size;
	maps.firstTexel = glm::vec2(-30.0f);
	maps.step = 30.0f;
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			height[y * size + x] = heightAt(maps.firstTexel + glm::vec2(x, y) * maps.step);
		}
	}
	maps.height = height.data();
	maps.surface = surface.data();
	maps.ids = ids.data();
	PlacementSettings s = Settings(glm::ivec2(0, 0));
	s.chunkTexels = 2 * chunkTexels;
	s.worldUnitsPerTexel = 1.0f;
	std::vector<Instance> coarse;
	PlaceChunk(maps, Plants(0.5f), models, s, coarse);
	REQUIRE(!coarse.empty());
	for (const Instance& i : coarse) {
		CHECK(i.position.x >= 0.0f);
		CHECK(i.position.x < 256.0f);
		CHECK(i.position.z >= 0.0f);
		CHECK(i.position.z < 256.0f);
		CHECK(i.position.y == doctest::Approx(heightAt(glm::vec2(i.position.x, i.position.z))).epsilon(1e-5));
	}

	//The four chunks of 128 m over it, maps of 1 m
	std::vector<Instance> fine;
	for (int y = 0; y < 2; y++) {
		for (int x = 0; x < 2; x++) {
			const glm::ivec2 chunk = glm::ivec2(x, y) * chunkTexels;
			PlacementSettings f = Settings(chunk);
			f.worldUnitsPerTexel = 1.0f;
			PlaceChunk(TestMaps(chunk, heightAt, glm::vec2(0.0f), 0).maps, Plants(0.5f), models, f, fine);
		}
	}
	using Key = std::tuple<long, long, int, int>;
	auto keys = [](const std::vector<Instance>& list) {
		std::set<Key> out;
		for (const Instance& i : list) {
			out.insert({ std::lround(i.position.x * 100.0f), std::lround(i.position.z * 100.0f), i.model, i.variant });
		}
		return out;
	};
	CHECK(keys(coarse) == keys(fine));
}

TEST_CASE("PlaceChunk: elevation seen through the height transform")
{
	//Height 0.5 over water at 0.1: elevation 0.44, below the range of the stone
	const std::vector<std::vector<biome::Plant>> stone{ { { "Stone", 0.5f, 1.0f, 1.0f, 90.0f, biome::Range{ 0.6f, 1.0f }, 0.0f } } };
	const TestMaps maps(glm::ivec2(0, 0), Flat, glm::vec2(0.0f), 0);
	std::vector<Instance> out;
	PlaceChunk(maps.maps, stone, models, Settings(glm::ivec2(0, 0)), out);
	CHECK(out.empty());

	//Seen as height 0.9 over water at 0.1: elevation 0.89
	PlacementSettings s = Settings(glm::ivec2(0, 0));
	s.elevationScale = 1.8f;
	s.elevationOffset = 0.0f;
	s.elevationWater = 0.1f;
	PlaceChunk(maps.maps, stone, models, s, out);
	REQUIRE(!out.empty());
	//Positions and heights stay those of the maps
	CHECK(out[0].position.y == doctest::Approx(0.5f));

	//Without its own water the water height of the maps is used untransformed: biome::Elevation(0.9, 0.1) as well
	out.clear();
	s.elevationWater = std::numeric_limits<float>::quiet_NaN();
	PlaceChunk(maps.maps, stone, models, s, out);
	CHECK(!out.empty());
	//Its own water above the transformed height: nothing has elevation in the range
	out.clear();
	s.elevationWater = 0.95f;
	PlaceChunk(maps.maps, stone, models, s, out);
	CHECK(out.empty());
}

TEST_CASE("PlaceChunk: river water through the river frame")
{
	//A bowl of 60 x 42 network cells holding a lake around cell (30, 21); the maps sample it every 2 m
	constexpr int netWidth = 60, netHeight = 42;
	auto bowlAt = [](float x, float y) {
		const bool edge = x <= 0.0f || y <= 0.0f || x >= netWidth - 1 || y >= netHeight - 1;
		return 0.2f + 0.0004f * ((x - 30.0f) * (x - 30.0f) + (y - 21.0f) * (y - 21.0f)) + (edge ? 1.0f : 0.0f);
	};
	HeightField bowl(netWidth, netHeight);
	for (int y = 0; y < netHeight; y++) {
		for (int x = 0; x < netWidth; x++) {
			bowl.At(x, y) = bowlAt(static_cast<float>(x), static_cast<float>(y));
		}
	}
	rivers::RiverConfig config;
	config.sourceArea = 2000.0f;
	config.meander = 0.0f;
	config.smoothing = 0;
	//The bowl is smaller than the default min lake area
	config.minLakeArea = 0.0f;
	const hydrology::Network net = hydrology::Compute(bowl, glm::vec2(0.0f), 1.0f, 0.0f, config);
	REQUIRE(net.lakes == 1);

	//Maps of 2 m per texel over the chunk at (0, 0), heights of the bowl at map position metres / 2
	constexpr int size = 68;
	std::vector<float> height(size * size);
	std::vector<glm::vec4> surface(height.size(), glm::vec4(0.0f));
	std::vector<int> ids(height.size(), 0);
	ChunkMaps maps;
	maps.size = size;
	maps.firstTexel = glm::vec2(-2.0f);
	maps.step = 2.0f;
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			const glm::vec2 cell = (maps.firstTexel + glm::vec2(x, y) * maps.step) * 0.5f;
			height[y * size + x] = bowlAt(std::clamp(cell.x, 1.0f, netWidth - 2.0f), std::clamp(cell.y, 1.0f, netHeight - 2.0f));
		}
	}
	maps.height = height.data();
	maps.surface = surface.data();
	maps.ids = ids.data();
	const std::vector<std::vector<biome::Plant>> stone{ { { "Stone", 1.0f, 1.0f, 1.0f, 90.0f, anywhere, 0.0f } } };
	PlacementSettings s = Settings(glm::ivec2(0, 0));
	s.worldUnitsPerTexel = 1.0f;
	s.waterHeight = 0.0f;
	auto inLake = [](const Instance& i) { return glm::length(glm::vec2(i.position.x, i.position.z) - glm::vec2(60.0f, 42.0f)) < 4.0f; };

	std::vector<Instance> dry;
	PlaceChunk(maps, stone, models, s, dry);
	CHECK(std::any_of(dry.begin(), dry.end(), inLake));

	s.rivers = &net;
	s.riverPositionScale = 0.5f;
	std::vector<Instance> wet;
	PlaceChunk(maps, stone, models, s, wet);
	REQUIRE(!wet.empty());
	CHECK(std::none_of(wet.begin(), wet.end(), inLake));
}

TEST_CASE("Morton: aligned squares of blocks are contiguous ranges")
{
	CHECK(Morton(0, 0) == 0);
	CHECK(Morton(1, 0) == 1);
	CHECK(Morton(0, 1) == 2);
	CHECK(Morton(1, 1) == 3);
	CHECK(Morton(2, 0) == 4);
	//The 2 x 2 square at (2, 2) of a 4 x 4 grid is 12..15
	std::set<uint32_t> square;
	for (uint32_t y = 2; y < 4; y++) {
		for (uint32_t x = 2; x < 4; x++) {
			square.insert(Morton(x, y));
		}
	}
	CHECK(square == std::set<uint32_t>{ 12, 13, 14, 15 });
}

TEST_CASE("SortByBlock: instances grouped by block in Morton order, starts cover them all")
{
	const glm::ivec2 chunk(128, 0);
	const glm::vec2 mapOrigin(-100.0f, 40.0f);
	const float units = 4.0f;
	std::vector<Instance> instances;
	//Blocks of 32 texels, 4 x 4 of them; one instance in the middle of every block, listed backwards
	for (int y = 3; y >= 0; y--) {
		for (int x = 3; x >= 0; x--) {
			Instance i;
			const glm::vec2 texel = glm::vec2(chunk) + glm::vec2(x * 32 + 16, y * 32 + 16);
			i.position = glm::vec3(mapOrigin.x + texel.x * units, 0.0f, mapOrigin.y + texel.y * units);
			i.variant = x + 4 * y;
			instances.push_back(i);
		}
	}
	const std::vector<uint32_t> starts = SortByBlock(instances, mapOrigin, units, chunk, 32, 4);
	REQUIRE(starts.size() == 17);
	CHECK(starts.front() == 0);
	CHECK(starts.back() == 16);
	for (uint32_t m = 0; m < 16; m++) {
		REQUIRE(starts[m + 1] - starts[m] == 1);
		const Instance& i = instances[starts[m]];
		CHECK(Morton(static_cast<uint32_t>(i.variant % 4), static_cast<uint32_t>(i.variant / 4)) == m);
	}
}

TEST_CASE("SortByBlock handles non-power-of-two blocksPerSide and zero inputs safely")
{
	std::vector<Instance> instances(3);
	instances[0].position = glm::vec3(10.0f, 0.0f, 10.0f);
	instances[1].position = glm::vec3(120.0f, 0.0f, 200.0f);
	instances[2].position = glm::vec3(240.0f, 0.0f, 240.0f);
	const std::vector<uint32_t> npot = SortByBlock(instances, glm::vec2(0.0f), 1.0f, glm::ivec2(0), 32, 3);
	CHECK(npot.back() == 3);
	CHECK(SortByBlock(instances, glm::vec2(0.0f), 1.0f, glm::ivec2(0), 32, 0).size() == 1);
}
