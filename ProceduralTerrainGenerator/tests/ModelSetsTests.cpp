#include "doctest/doctest.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "ModelSets.h"

namespace {
	//Fresh, empty folder for one test
	std::filesystem::path TestDir(const char* name)
	{
		const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ptg_model_sets_" + std::string(name));
		std::filesystem::remove_all(dir);
		std::filesystem::create_directories(dir);
		return dir;
	}

	void WriteText(const std::filesystem::path& file, const std::string& text)
	{
		std::filesystem::create_directories(file.parent_path());
		std::ofstream out(file, std::ios::binary);
		out << text;
	}

	const char* defaultList = R"({
		"lodTriangles": { "tree": [ 150000, 30000, 6000 ], "shrub": [ 4000, 1000, 250 ], "rock": [ 4000, 1000, 250 ] },
		"fallback": { "tree": "Deciduous tree", "shrub": "Shrub", "rock": "Rock" },
		"models": [
			{ "name": "Fir", "asset": "fir_tree_01", "kind": "tree", "lods": [ 150000, 30000, 12000 ] },
			{ "name": "Deciduous tree", "asset": "tree_small_02", "kind": "tree" },
			{ "name": "Fern", "asset": "fern_02", "kind": "shrub" },
			{ "name": "Shrub", "asset": "shrub_02", "kind": "shrub" },
			{ "name": "Rock", "asset": "rock_07", "kind": "rock" }
		]
	})";
}

TEST_CASE("ReadSet: default list with LOD defaults by kind, user file appended and replacing by name")
{
	const std::filesystem::path dir = TestDir("default");
	WriteText(dir / "vegetation_models.json", defaultList);
	WriteText(dir / "vegetation_models.user.json", R"({ "models": [
		{ "name": "Fern", "asset": "my_fern", "kind": "shrub" },
		{ "name": "Cactus", "asset": "cactus", "kind": "shrub", "scale": 0.5 }
	] })");
	modelsets::Set set;
	std::string error;
	REQUIRE_MESSAGE(modelsets::ReadSet(dir, modelsets::defaultId, set, error), error);
	CHECK(set.id == "default");
	CHECK(set.folder == dir);
	REQUIRE(set.models.size() == 6);
	CHECK(set.models[0].lods == std::vector<uint32_t>{ 150000, 30000, 12000 });
	CHECK(set.models[1].lods == std::vector<uint32_t>{ 150000, 30000, 6000 });
	CHECK(set.models[2].name == "Fern");
	CHECK(set.models[2].asset == "my_fern");
	CHECK(set.models[2].lods == std::vector<uint32_t>{ 4000, 1000, 250 });
	CHECK(set.models[5].name == "Cactus");
	CHECK(set.models[5].scale == 0.5f);
	CHECK(set.fallback.at("tree") == "Deciduous tree");
	CHECK(set.fallback.at("rock") == "Rock");

	//Without the user file: the list as it is
	std::filesystem::remove(dir / "vegetation_models.user.json");
	REQUIRE(modelsets::ReadSet(dir, modelsets::defaultId, set, error));
	CHECK(set.models.size() == 5);
	CHECK(set.models[2].asset == "fern_02");

	//An error in the user file reports the user file path
	WriteText(dir / "vegetation_models.user.json", "{ broken");
	CHECK_FALSE(modelsets::ReadSet(dir, modelsets::defaultId, set, error));
	CHECK(error.find("vegetation_models.user.json") != std::string::npos);
}

TEST_CASE("ReadSet: set folder, scale and fallback; bad files are errors")
{
	const std::filesystem::path dir = TestDir("set");
	WriteText(dir / "sets" / "light" / "set.json", R"({
		"lodTriangles": { "tree": [ 2000, 500 ], "shrub": [ 300 ] },
		"fallback": { "tree": "Low tree" },
		"models": [ { "name": "Low tree", "asset": "low_tree", "kind": "tree", "scale": 0.01 } ]
	})");
	modelsets::Set set;
	std::string error;
	REQUIRE_MESSAGE(modelsets::ReadSet(dir, "light", set, error), error);
	CHECK(set.id == "light");
	CHECK(set.folder == dir / "sets" / "light");
	REQUIRE(set.models.size() == 1);
	CHECK(set.models[0].scale == doctest::Approx(0.01f));
	CHECK(set.models[0].lods == std::vector<uint32_t>{ 2000, 500 });
	CHECK(set.fallback.at("tree") == "Low tree");
	CHECK(set.fallback.count("shrub") == 0);

	WriteText(dir / "sets" / "zero" / "set.json", R"({ "lodTriangles": { "tree": [ 100 ] },
		"models": [ { "name": "A", "asset": "a", "kind": "tree", "scale": 0 } ] })");
	CHECK_FALSE(modelsets::ReadSet(dir, "zero", set, error));
	CHECK_FALSE(error.empty());

	WriteText(dir / "sets" / "twice" / "set.json", R"({ "lodTriangles": { "tree": [ 100 ] },
		"models": [ { "name": "A", "asset": "a", "kind": "tree" }, { "name": "A", "asset": "b", "kind": "tree" } ] })");
	CHECK_FALSE(modelsets::ReadSet(dir, "twice", set, error));

	WriteText(dir / "sets" / "nolods" / "set.json", R"({ "lodTriangles": { "tree": [ 100 ] },
		"models": [ { "name": "A", "asset": "a", "kind": "rock" } ] })");
	CHECK_FALSE(modelsets::ReadSet(dir, "nolods", set, error));

	CHECK_FALSE(modelsets::ReadSet(dir, "missing", set, error));

	WriteText(dir / "sets" / "empty" / "set.json", R"({ "lodTriangles": { "tree": [ 100 ] }, "models": [] })");
	CHECK_FALSE(modelsets::ReadSet(dir, "empty", set, error));
}

TEST_CASE("ListSets: default first, then set folders with set.json, sorted")
{
	const std::filesystem::path dir = TestDir("list");
	WriteText(dir / "vegetation_models.json", defaultList);
	WriteText(dir / "sets" / "b" / "set.json", "{}");
	WriteText(dir / "sets" / "a" / "set.json", "{}");
	std::filesystem::create_directories(dir / "sets" / "empty");
	CHECK(modelsets::ListSets(dir) == std::vector<std::string>{ "default", "a", "b" });
}

TEST_CASE("StandInAliases: missing names of a kind go to that kind's fallback, real names never aliased")
{
	const std::unordered_map<std::string, std::string> known = {
		{ "Fir", "tree" }, { "Fern", "shrub" }, { "Rock", "rock" }, { "Low tree", "tree" }, { "Bush", "shrub" }, { "Pine", "tree" } };
	modelsets::Set active;
	active.models = { { "Low tree", "low_tree", "tree" }, { "Bush", "bush", "shrub" } };
	active.fallback = { { "tree", "Low tree" }, { "shrub", "Bush" } };
	const std::vector<std::vector<std::string>> aliases = modelsets::StandInAliases(active, known);
	REQUIRE(aliases.size() == 2);
	CHECK(aliases[0] == std::vector<std::string>{ "Fir", "Pine" });
	CHECK(aliases[1] == std::vector<std::string>{ "Fern" });
}

TEST_CASE("StandInAliases: a fallback naming a model the set lacks gives nothing")
{
	const std::unordered_map<std::string, std::string> known = { { "Fir", "tree" }, { "Low tree", "tree" } };
	modelsets::Set active;
	active.models = { { "Low tree", "low_tree", "tree" } };
	active.fallback = { { "tree", "Nowhere" } };
	const std::vector<std::vector<std::string>> aliases = modelsets::StandInAliases(active, known);
	REQUIRE(aliases.size() == 1);
	CHECK(aliases[0].empty());
}

TEST_CASE("KnownKinds: names of every set, the default set decides first")
{
	const std::filesystem::path dir = TestDir("kinds");
	WriteText(dir / "vegetation_models.json", defaultList);
	WriteText(dir / "sets" / "light" / "set.json", R"({ "lodTriangles": { "tree": [ 100 ], "rock": [ 100 ] },
		"models": [ { "name": "Low tree", "asset": "low", "kind": "tree" }, { "name": "Fern", "asset": "f", "kind": "rock" } ] })");
	WriteText(dir / "sets" / "broken" / "set.json", "{ not json");
	const std::unordered_map<std::string, std::string> kinds = modelsets::KnownKinds(dir);
	CHECK(kinds.at("Fir") == "tree");
	CHECK(kinds.at("Fern") == "shrub");
	CHECK(kinds.at("Low tree") == "tree");
	CHECK(kinds.size() == 6);
}

TEST_CASE("Paths: default set keeps today's paths, other sets get their folder, cache subfolder and export prefix")
{
	const std::filesystem::path dir = TestDir("paths");
	modelsets::Set base;
	base.id = modelsets::defaultId;
	base.folder = dir;
	const modelsets::Entry fir{ "Fir", "fir_tree_01", "tree" };
	CHECK(modelsets::SourceFile(base, fir) == dir / "models" / "fir_tree_01" / "fir_tree_01.gltf");
	CHECK(modelsets::CacheFile(dir, base, fir) == dir / "cache" / "fir_tree_01.mesh");
	CHECK(modelsets::ExportAsset(base, fir) == "fir_tree_01");

	modelsets::Set light;
	light.id = "light";
	light.folder = dir / "sets" / "light";
	const modelsets::Entry low{ "Low tree", "low_tree", "tree" };
	CHECK(modelsets::SourceFile(light, low) == light.folder / "models" / "low_tree" / "low_tree.gltf");
	WriteText(light.folder / "models" / "low_tree" / "low_tree.glb", "glb");
	CHECK(modelsets::SourceFile(light, low) == light.folder / "models" / "low_tree" / "low_tree.glb");
	CHECK(modelsets::CacheFile(dir, light, low) == dir / "cache" / "light" / "low_tree.mesh");
	CHECK(modelsets::ExportAsset(light, low) == "light_low_tree");
}

TEST_CASE("Settings: round trip, missing and damaged files give defaults")
{
	const std::filesystem::path dir = TestDir("settings");
	const std::filesystem::path file = dir / "settings" / "assets.json";
	modelsets::Settings read = modelsets::ReadSettings(file);
	CHECK(read.modelSet == "default");
	CHECK(read.textureSet == "default");

	modelsets::Settings written;
	written.modelSet = "light";
	written.textureSet = "small";
	std::string error;
	REQUIRE_MESSAGE(modelsets::WriteSettings(file, written, error), error);
	read = modelsets::ReadSettings(file);
	CHECK(read.modelSet == "light");
	CHECK(read.textureSet == "small");

	WriteText(file, "{ damaged");
	read = modelsets::ReadSettings(file);
	CHECK(read.modelSet == "default");
}
