#include "doctest/doctest.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "MaterialSets.h"

namespace {
	//Fresh, empty folder for one test
	std::filesystem::path TestDir(const char* name)
	{
		const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ptg_material_sets_" + std::string(name));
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

	//"materials" array of count materials named M0, M1...
	std::string Materials(int count)
	{
		std::string list;
		for (int i = 0; i < count; i++) {
			list += (i ? ", " : "") + std::string(R"({ "name": "M)") + std::to_string(i) + R"(", "asset": "a)" + std::to_string(i) + R"(" })";
		}
		return "[ " + list + " ]";
	}
}

TEST_CASE("Material ReadSet: default list, user file appended, fallback by name")
{
	const std::filesystem::path dir = TestDir("default");
	WriteText(dir / "terrain_materials.json", R"({ "fallback": "Rock", "materials": [
		{ "name": "Grass", "asset": "Grass004", "tileSize": 4.0, "fallbackColor": [0.3, 0.4, 0.15], "cliffMaterial": "Rock", "grass": 1.0 },
		{ "name": "Rock", "asset": "Rock030", "tileSize": 6.0 }
	] })");
	WriteText(dir / "terrain_materials.user.json", R"({ "materials": [
		{ "name": "Grass", "asset": "my_grass" },
		{ "name": "Moss", "asset": "moss", "cliffMaterial": "Rock" }
	] })");
	materialsets::Set set;
	std::string error;
	REQUIRE_MESSAGE(materialsets::ReadSet(dir, materialsets::defaultId, set, error), error);
	CHECK(set.id == "default");
	REQUIRE(set.materials.size() == 3);
	CHECK(set.materials[0].asset == "my_grass");
	CHECK(set.materials[1].name == "Rock");
	CHECK(set.materials[1].tileSize == 6.0f);
	CHECK(set.materials[2].name == "Moss");
	CHECK(set.materials[2].cliffMaterial == 1);
	CHECK(set.materials[1].cliffMaterial == 1);
	CHECK(set.fallback == 1);
	CHECK(set.folder == dir / "terrain");
	CHECK(set.resolution == 0);

	//Without the user file: the list as it is
	std::filesystem::remove(dir / "terrain_materials.user.json");
	REQUIRE(materialsets::ReadSet(dir, materialsets::defaultId, set, error));
	REQUIRE(set.materials.size() == 2);
	CHECK(set.materials[0].asset == "Grass004");
	CHECK(set.materials[0].cliffMaterial == 1);
	CHECK(set.materials[0].grass == 1.0f);
	CHECK(set.materials[0].grassColor == set.materials[0].fallbackColor);

	//Duplicate inside the user file or bad JSON reports the user file
	WriteText(dir / "terrain_materials.user.json", R"({ "materials": [
		{ "name": "Moss", "asset": "a" },
		{ "name": "Moss", "asset": "b" }
	] })");
	CHECK_FALSE(materialsets::ReadSet(dir, materialsets::defaultId, set, error));
	CHECK(error.find("terrain_materials.user.json") != std::string::npos);
}

TEST_CASE("Material ReadSet: set folder, resolution, unknown fallback = 0, bad files are errors")
{
	const std::filesystem::path dir = TestDir("sets");
	WriteText(dir / "sets" / "light" / "set.json", R"({ "resolution": 512, "fallback": "Nope", "materials": [
		{ "name": "Sand", "asset": "Ground080" }, { "name": "Snow", "asset": "snow_02", "cliffMaterial": "Unknown" }
	] })");
	materialsets::Set set;
	std::string error;
	REQUIRE_MESSAGE(materialsets::ReadSet(dir, "light", set, error), error);
	CHECK(set.id == "light");
	CHECK(set.folder == dir / "sets" / "light");
	CHECK(set.resolution == 512);
	CHECK(set.fallback == 0);
	CHECK(set.materials[1].cliffMaterial == 1);

	CHECK_FALSE(materialsets::ReadSet(dir, "missing", set, error));
	const std::vector<std::string> bad = {
		R"({ "materials": )" + Materials(17) + " }",
		R"({ "materials": [] })",
		R"({ "materials": [ { "name": "A", "asset": "a" }, { "name": "A", "asset": "b" } ] })",
		R"({ "materials": [ { "name": "A", "asset": "a", "tileSize": 0 } ] })",
		R"({ "resolution": 8, "materials": )" + Materials(1) + " }",
		R"({ "resolution": 9000, "materials": )" + Materials(1) + " }",
		R"({ "resolution": "big", "materials": )" + Materials(1) + " }",
	};
	for (size_t i = 0; i < bad.size(); i++) {
		CAPTURE(i);
		WriteText(dir / "sets" / "bad" / "set.json", bad[i]);
		CHECK_FALSE(materialsets::ReadSet(dir, "bad", set, error));
	}
	WriteText(dir / "sets" / "full" / "set.json", R"({ "materials": )" + Materials(16) + " }");
	CHECK(materialsets::ReadSet(dir, "full", set, error));
}

TEST_CASE("Material ReadSet reads the light set.json of tools/fetch_textures.py --set light")
{
	//tests/data/light_set.json = light_set_json(terrain_materials.json), pinned by tools/test_fetchers.py
	const std::filesystem::path fixture = std::filesystem::path(PTG_TESTS_DIR) / "data" / "light_set.json";
	REQUIRE(std::filesystem::exists(fixture));
	const std::filesystem::path dir = TestDir("light_fixture");
	std::filesystem::create_directories(dir / "sets" / "light");
	std::filesystem::copy_file(fixture, dir / "sets" / "light" / "set.json");
	materialsets::Set set;
	std::string error;
	REQUIRE_MESSAGE(materialsets::ReadSet(dir, "light", set, error), error);
	CHECK(set.resolution == 512);
	REQUIRE(set.materials.size() >= 1);
	CHECK(set.materials[static_cast<size_t>(set.fallback)].name == "Grass");
}

TEST_CASE("Material ListSets: default first, then folders with set.json sorted")
{
	const std::filesystem::path dir = TestDir("list");
	WriteText(dir / "sets" / "b" / "set.json", "{}");
	WriteText(dir / "sets" / "a" / "set.json", "{}");
	WriteText(dir / "sets" / "default" / "set.json", "{}");
	std::filesystem::create_directories(dir / "sets" / "c");
	CHECK(materialsets::ListSets(dir) == std::vector<std::string>{ "default", "a", "b" });
	CHECK(materialsets::ListSets(TestDir("empty")) == std::vector<std::string>{ "default" });
}

TEST_CASE("Material MapFile prefers jpg, then jpeg, then png")
{
	const std::filesystem::path dir = TestDir("maps");
	CHECK(materialsets::MapFile(dir, "albedo").empty());
	WriteText(dir / "albedo.png", "x");
	CHECK(materialsets::MapFile(dir, "albedo") == dir / "albedo.png");
	WriteText(dir / "albedo.jpeg", "x");
	CHECK(materialsets::MapFile(dir, "albedo") == dir / "albedo.jpeg");
	WriteText(dir / "albedo.jpg", "x");
	CHECK(materialsets::MapFile(dir, "albedo") == dir / "albedo.jpg");
	CHECK(materialsets::MapFile(dir, "normal").empty());
}

TEST_CASE("Material Resolve")
{
	CHECK(materialsets::Resolve(3, 11, 0) == 3);
	CHECK(materialsets::Resolve(12, 11, 0) == 0);
	CHECK(materialsets::Resolve(12, 4, 2) == 2);
	CHECK(materialsets::Resolve(5, 4, 9) == 3);
	CHECK(materialsets::Resolve(-1, 4, 2) == -1);
}

TEST_CASE("ResampleImage")
{
	//A constant image stays constant, whatever the shape
	const std::vector<unsigned char> constant(3 * 5 * 3, 77);
	const std::vector<unsigned char> square = materialsets::ResampleImage(constant, 3, 5, 3, 4);
	REQUIRE(square.size() == 4u * 4u * 3u);
	for (unsigned char v : square) {
		CHECK(v == 77);
	}

	//Shrinking averages the area of each texel
	const std::vector<unsigned char> blocks = { 10, 10, 20, 20, 10, 10, 20, 20, 30, 30, 40, 40, 30, 30, 40, 40 };
	CHECK(materialsets::ResampleImage(blocks, 4, 4, 1, 2) == std::vector<unsigned char>{ 10, 20, 30, 40 });

	//The same size is a copy
	const std::vector<unsigned char> small = { 0, 100, 100, 0 };
	CHECK(materialsets::ResampleImage(small, 2, 2, 1, 2) == small);

	//Growing interpolates between the source texels
	const std::vector<unsigned char> grown = materialsets::ResampleImage(small, 2, 2, 1, 4);
	REQUIRE(grown.size() == 16u);
	for (unsigned char v : grown) {
		CHECK(v <= 100);
	}
	auto at = [&](int x, int y) { return static_cast<int>(grown[y * 4 + x]); };
	CHECK(at(0, 0) < 50);
	CHECK(at(2, 2) < 50);
	CHECK(at(2, 0) > 50);
}
