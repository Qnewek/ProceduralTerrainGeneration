#include "doctest/doctest.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <lodepng.h>

#include "AssetImport.h"
#include "MaterialSets.h"
#include "ModelSets.h"

using assetimport::MapKind;

namespace {
	//Fresh, empty folder for one test
	std::filesystem::path TestDir(const char* name)
	{
		const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ptg_asset_import_" + std::string(name));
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

	std::string ReadText(const std::filesystem::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), {});
	}

	//RGB PNG of the given pixels (width x 1)
	void WritePng(const std::filesystem::path& file, const std::vector<unsigned char>& rgb)
	{
		std::filesystem::create_directories(file.parent_path());
		std::vector<unsigned char> png;
		REQUIRE(lodepng::encode(png, rgb, static_cast<unsigned>(rgb.size() / 3), 1, LCT_RGB, 8) == 0);
		std::ofstream out(file, std::ios::binary);
		out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
	}

	//glTF text referencing a buffer and an image by URI
	std::string Gltf(const std::string& bufferUri, const std::string& imageUri)
	{
		return R"({ "asset": { "version": "2.0" }, "buffers": [ { "uri": ")" + bufferUri + R"(", "byteLength": 4 } ], "images": [ { "uri": ")"
			+ imageUri + R"(" } ] })";
	}

	std::string Materials(int count)
	{
		std::string list;
		for (int i = 0; i < count; i++) {
			list += (i ? ", " : "") + std::string(R"({ "name": "M)") + std::to_string(i) + R"(", "asset": "a)" + std::to_string(i) + R"(" })";
		}
		return R"({ "materials": [ )" + list + " ] }";
	}
}

TEST_CASE("AssetName and SetId sanitize and keep names unique")
{
	const std::filesystem::path dir = TestDir("names");
	CHECK(assetimport::AssetName("Big Tree (v2)", dir) == "big_tree_v2");
	std::filesystem::create_directories(dir / "big_tree_v2");
	CHECK(assetimport::AssetName("Big Tree (v2)", dir) == "big_tree_v2_2");
	std::filesystem::create_directories(dir / "big_tree_v2_2");
	CHECK(assetimport::AssetName("Big Tree (v2)", dir) == "big_tree_v2_3");
	CHECK(assetimport::AssetName("***", dir) == "asset");
	CHECK(assetimport::SetId("  ") == "");
	CHECK(assetimport::SetId("My Low-Poly Set") == "my_low_poly_set");
	CHECK(assetimport::DisplayName("tree_small_02") == "Tree small 02");
	CHECK(assetimport::DisplayName("rock-big") == "Rock big");
}

TEST_CASE("ReferencedFiles decodes URIs, keeps subfolders, refuses ..")
{
	const std::filesystem::path dir = TestDir("references");
	WriteText(dir / "oak.gltf", Gltf("mesh%20data.bin", "textures/leaf.png"));
	std::vector<std::filesystem::path> relative;
	std::string error;
	REQUIRE_MESSAGE(assetimport::ReferencedFiles(dir / "oak.gltf", relative, error), error);
	CHECK(relative == std::vector<std::filesystem::path>{ "mesh data.bin", "textures/leaf.png" });

	WriteText(dir / "embedded.gltf", Gltf("data:application/octet-stream;base64,AAAAAA==", "leaf.png"));
	REQUIRE(assetimport::ReferencedFiles(dir / "embedded.gltf", relative, error));
	CHECK(relative == std::vector<std::filesystem::path>{ "leaf.png" });

	WriteText(dir / "outside.gltf", Gltf("../outside.bin", "leaf.png"));
	CHECK_FALSE(assetimport::ReferencedFiles(dir / "outside.gltf", relative, error));

	//A .gltf whose scene lists a child node (Kenney / UniGLTF style) is repaired before listing references
	WriteText(dir / "child_scene.gltf", R"({
		"asset": { "version": "2.0" },
		"buffers": [ { "uri": "child.bin", "byteLength": 4 } ],
		"images": [ { "uri": "leaf.png" } ],
		"nodes": [ { "name": "parent", "children": [ 1 ] }, { "name": "child" } ],
		"scenes": [ { "nodes": [ 1 ] } ]
	})");
	REQUIRE_MESSAGE(assetimport::ReferencedFiles(dir / "child_scene.gltf", relative, error), error);
	CHECK(relative == std::vector<std::filesystem::path>{ "child.bin", "leaf.png" });
}

TEST_CASE("CopyModel copies the glTF with its files, a GLB alone, and leaves nothing on failure")
{
	const std::filesystem::path dir = TestDir("copy_model");
	const std::filesystem::path source = dir / "download", models = dir / "set" / "models";
	WriteText(source / "Oak.gltf", Gltf("mesh%20data.bin", "textures/leaf.png"));
	WriteText(source / "mesh data.bin", "abcd");
	WritePng(source / "textures" / "leaf.png", { 0, 255, 0 });
	WriteText(source / "Rock.glb", "glTF");
	std::string error;
	REQUIRE_MESSAGE(assetimport::CopyModel(source / "Oak.gltf", models, "oak", error), error);
	CHECK(std::filesystem::exists(models / "oak" / "oak.gltf"));
	CHECK(std::filesystem::exists(models / "oak" / "mesh data.bin"));
	CHECK(std::filesystem::exists(models / "oak" / "textures" / "leaf.png"));
	REQUIRE(assetimport::CopyModel(source / "Rock.glb", models, "rock", error));
	CHECK(std::filesystem::exists(models / "rock" / "rock.glb"));

	WriteText(source / "Broken.gltf", Gltf("missing.bin", "textures/leaf.png"));
	CHECK_FALSE(assetimport::CopyModel(source / "Broken.gltf", models, "broken", error));
	CHECK_FALSE(std::filesystem::exists(models / "broken"));

	WriteText(source / "NotModel.obj", "v 0 0 0\n");
	CHECK_FALSE(assetimport::CopyModel(source / "NotModel.obj", models, "not_model", error));
	CHECK_FALSE(std::filesystem::exists(models / "not_model"));
}

TEST_CASE("CopyModel copies a file referenced twice once")
{
	const std::filesystem::path dir = TestDir("copy_model_twice");
	const std::filesystem::path source = dir / "download", models = dir / "set" / "models";
	//Two images on one file, once written with ./
	WriteText(source / "Bush.gltf", R"({ "asset": { "version": "2.0" }, "buffers": [ { "uri": "bush.bin", "byteLength": 4 } ],
		"images": [ { "uri": "textures/leaf.png" }, { "uri": "./textures/leaf.png" } ] })");
	WriteText(source / "bush.bin", "abcd");
	WritePng(source / "textures" / "leaf.png", { 0, 255, 0 });
	std::vector<std::filesystem::path> relative;
	std::string error;
	REQUIRE_MESSAGE(assetimport::ReferencedFiles(source / "Bush.gltf", relative, error), error);
	CHECK(relative == std::vector<std::filesystem::path>{ "bush.bin", "textures/leaf.png" });
	REQUIRE_MESSAGE(assetimport::CopyModel(source / "Bush.gltf", models, "bush", error), error);
	CHECK(std::filesystem::exists(models / "bush" / "textures" / "leaf.png"));
}

TEST_CASE("Classify map kinds from file names")
{
	using assetimport::Classify;
	CHECK(Classify("Ground037_2K_Color.jpg") == MapKind::ALBEDO);
	CHECK(Classify("forrest_ground_01_diff_2k.jpg") == MapKind::ALBEDO);
	CHECK(Classify("Rock_BaseColor.png") == MapKind::ALBEDO);
	CHECK(Classify("Ground037_2K_NormalGL.jpg") == MapKind::NORMAL);
	CHECK(Classify("Ground037_2K_NormalDX.jpg") == MapKind::NORMAL_DX);
	CHECK(Classify("rock_nor_gl_2k.png") == MapKind::NORMAL);
	CHECK(Classify("rock_nor_dx_2k.png") == MapKind::NORMAL_DX);
	CHECK(Classify("rock_rough_2k.jpg") == MapKind::ROUGHNESS);
	CHECK(Classify("Ground037_2K_AmbientOcclusion.jpg") == MapKind::AO);
	CHECK(Classify("Ground037_2K_Displacement.jpg") == MapKind::HEIGHT);
	CHECK(Classify("readme.txt") == MapKind::NONE);
	CHECK(Classify("preview.jpg") == MapKind::NONE);
	CHECK(Classify("Rock_Color.tif") == MapKind::NONE);
}

TEST_CASE("FindMaps prefers the OpenGL normal map; CopyMaterial normalizes names")
{
	const std::filesystem::path dir = TestDir("maps");
	const std::filesystem::path folder = dir / "download";
	for (const char* name : { "a_diff.jpg", "a_nor_dx.jpg", "a_nor_gl.jpg" }) {
		WriteText(folder / name, "x");
	}
	WritePng(folder / "a_rough.png", { 10, 10, 10 });
	assetimport::MaterialMaps maps = assetimport::FindMaps(folder);
	CHECK(maps.albedo == folder / "a_diff.jpg");
	CHECK(maps.normal == folder / "a_nor_gl.jpg");
	CHECK_FALSE(maps.normalIsDirectX);
	CHECK(maps.roughness == folder / "a_rough.png");
	CHECK(maps.ao.empty());

	std::filesystem::remove(folder / "a_nor_gl.jpg");
	maps = assetimport::FindMaps(folder);
	CHECK(maps.normal == folder / "a_nor_dx.jpg");
	CHECK(maps.normalIsDirectX);

	const std::filesystem::path set = dir / "set";
	std::string error;
	REQUIRE_MESSAGE(assetimport::CopyMaterial(maps, set, "mat", error), error);
	CHECK(std::filesystem::exists(set / "mat" / "albedo.jpg"));
	CHECK(std::filesystem::exists(set / "mat" / "normal.jpg"));
	CHECK(std::filesystem::exists(set / "mat" / "roughness.png"));
	CHECK_FALSE(std::filesystem::exists(set / "mat" / "ao.jpg"));

	maps.albedo.clear();
	CHECK_FALSE(assetimport::CopyMaterial(maps, set, "bare", error));
	CHECK_FALSE(std::filesystem::exists(set / "bare"));
}

TEST_CASE("AverageColor of a PNG")
{
	const std::filesystem::path dir = TestDir("average");
	WritePng(dir / "two.png", { 255, 0, 0, 0, 0, 255 });
	glm::vec3 color(0.0f);
	REQUIRE(assetimport::AverageColor(dir / "two.png", color));
	CHECK(color.r == doctest::Approx(0.5f).epsilon(0.01));
	CHECK(color.g == doctest::Approx(0.0f));
	CHECK(color.b == doctest::Approx(0.5f).epsilon(0.01));
	CHECK_FALSE(assetimport::AverageColor(dir / "missing.png", color));
}

TEST_CASE("AppendModel and AppendMaterial write the user file of the default set and refuse duplicates and a full list")
{
	const std::filesystem::path dir = TestDir("append");
	CHECK(assetimport::ModelListFile(dir, "default") == dir / "vegetation_models.user.json");
	CHECK(assetimport::ModelListFile(dir, "light") == dir / "sets" / "light" / "set.json");
	CHECK(assetimport::MaterialListFile(dir, "default") == dir / "terrain_materials.user.json");
	CHECK(assetimport::MaterialListFile(dir, "light") == dir / "sets" / "light" / "set.json");

	const std::string base = R"({ "lodTriangles": { "tree": [ 1000 ], "shrub": [ 100 ] }, "models": [ { "name": "Oak", "asset": "oak", "kind": "tree" } ] })";
	WriteText(dir / "vegetation_models.json", base);
	modelsets::Entry entry;
	entry.name = "Bush";
	entry.asset = "bush";
	entry.kind = "shrub";
	entry.scale = 0.5f;
	std::string error;
	REQUIRE_MESSAGE(assetimport::AppendModel(assetimport::ModelListFile(dir, "default"), entry, error), error);
	modelsets::Set set;
	REQUIRE_MESSAGE(modelsets::ReadSet(dir, modelsets::defaultId, set, error), error);
	REQUIRE(set.models.size() == 2);
	CHECK(set.models[1].name == "Bush");
	CHECK(set.models[1].scale == 0.5f);
	CHECK(set.models[1].lods == std::vector<uint32_t>{ 100 });
	CHECK_FALSE(assetimport::AppendModel(assetimport::ModelListFile(dir, "default"), entry, error));
	entry.scale = 2.0f;
	REQUIRE_MESSAGE(assetimport::AppendModel(assetimport::ModelListFile(dir, "default"), entry, error, true), error);
	REQUIRE_MESSAGE(modelsets::ReadSet(dir, modelsets::defaultId, set, error), error);
	REQUIRE(set.models.size() == 2);
	CHECK(set.models[1].scale == 2.0f);
	CHECK(ReadText(dir / "vegetation_models.json") == base);

	TerrainMaterial moss;
	moss.name = "Moss";
	moss.asset = "moss";
	REQUIRE_MESSAGE(assetimport::AppendMaterial(assetimport::MaterialListFile(dir, "default"), moss, "Rock", error), error);
	CHECK(ReadText(assetimport::MaterialListFile(dir, "default")).find("\"cliffMaterial\": \"Rock\"") != std::string::npos);
	WriteText(dir / "sets" / "full" / "set.json", Materials(16));
	CHECK_FALSE(assetimport::AppendMaterial(assetimport::MaterialListFile(dir, "full"), moss, "", error));
	TerrainMaterial replacement;
	replacement.name = "M0";
	replacement.asset = "m0_new";
	replacement.tileSize = 12.0f;
	REQUIRE_MESSAGE(assetimport::AppendMaterial(assetimport::MaterialListFile(dir, "full"), replacement, "", error, true), error);
	materialsets::Set full;
	REQUIRE_MESSAGE(materialsets::ReadSet(dir, "full", full, error), error);
	REQUIRE(full.materials.size() == 16);
	CHECK(full.materials[0].asset == "m0_new");
	CHECK(full.materials[0].tileSize == 12.0f);
}

TEST_CASE("ScanModels and ScanMaterials list a folder")
{
	const std::filesystem::path dir = TestDir("scan");
	WriteText(dir / "a.glb", "glTF");
	WriteText(dir / "sub" / "b.gltf", "{}");
	WriteText(dir / "notes.txt", "x");
	WriteText(dir / "grass" / "Grass_Color.jpg", "x");
	WriteText(dir / "rock" / "rock_diff.png", "x");
	std::filesystem::create_directories(dir / "empty");
	const std::vector<assetimport::ModelRow> models = assetimport::ScanModels(dir);
	REQUIRE(models.size() == 2);
	CHECK(models[0].file == dir / "a.glb");
	CHECK(models[0].name == "A");
	CHECK(models[1].file == dir / "sub" / "b.gltf");
	const std::vector<assetimport::MaterialRow> materials = assetimport::ScanMaterials(dir);
	REQUIRE(materials.size() == 2);
	CHECK(materials[0].folder == dir / "grass");
	CHECK(materials[0].name == "Grass");
	CHECK(materials[1].maps.albedo == dir / "rock" / "rock_diff.png");
}

TEST_CASE("WriteModelSet and WriteMaterialSet create readable sets and refuse bad ids")
{
	const std::filesystem::path dir = TestDir("write_sets");
	WriteText(dir / "download" / "Oak.glb", "glTF");
	WriteText(dir / "download" / "Bush.glb", "glTF");
	std::vector<assetimport::ModelRow> rows = assetimport::ScanModels(dir / "download");
	REQUIRE(rows.size() == 2);
	rows[0].kind = "shrub";
	std::string error;
	REQUIRE_MESSAGE(assetimport::WriteModelSet(dir, "light", rows, { { "tree", "Oak" } }, error), error);
	modelsets::Set set;
	REQUIRE_MESSAGE(modelsets::ReadSet(dir, "light", set, error), error);
	CHECK(set.fallback.at("tree") == "Oak");
	REQUIRE(set.models.size() == 2);
	CHECK(set.models[1].lods == std::vector<uint32_t>{ 150000, 30000, 6000 });
	CHECK(std::filesystem::exists(modelsets::SourceFile(set, set.models[0])));
	CHECK_FALSE(assetimport::WriteModelSet(dir, "", rows, {}, error));
	CHECK_FALSE(assetimport::WriteModelSet(dir, "default", rows, {}, error));
	CHECK_FALSE(assetimport::WriteModelSet(dir, "light", rows, {}, error));

	WritePng(dir / "download" / "grass" / "Grass_Color.png", { 50, 100, 150 });
	std::vector<assetimport::MaterialRow> materials = assetimport::ScanMaterials(dir / "download");
	REQUIRE(materials.size() == 1);
	const std::filesystem::path textureDir = dir / "textures";
	REQUIRE_MESSAGE(assetimport::WriteMaterialSet(textureDir, "light", materials, "Grass", 512, error), error);
	materialsets::Set textures;
	REQUIRE_MESSAGE(materialsets::ReadSet(textureDir, "light", textures, error), error);
	CHECK(textures.resolution == 512);
	REQUIRE(textures.materials.size() == 1);
	CHECK(textures.materials[0].fallbackColor.b == doctest::Approx(150.0f / 255.0f).epsilon(0.01));
	CHECK(std::filesystem::exists(textures.folder / textures.materials[0].asset / "albedo.png"));

	std::vector<assetimport::MaterialRow> many(17, materials[0]);
	for (size_t i = 0; i < many.size(); i++) {
		many[i].name = "M" + std::to_string(i);
	}
	CHECK_FALSE(assetimport::WriteMaterialSet(textureDir, "more", many, "M0", 0, error));
	CHECK_FALSE(std::filesystem::exists(textureDir / "sets" / "more"));
	CHECK_FALSE(assetimport::WriteMaterialSet(textureDir, "tiny_res", materials, "Grass", 8, error));
	CHECK_FALSE(std::filesystem::exists(textureDir / "sets" / "tiny_res"));
	CHECK_FALSE(assetimport::WriteMaterialSet(textureDir, "huge_res", materials, "Grass", 9000, error));
	CHECK_FALSE(std::filesystem::exists(textureDir / "sets" / "huge_res"));
}

TEST_CASE("MapsFor takes the maps of the chosen albedo only; MaterialName drops map and size tokens")
{
	const std::filesystem::path dir = TestDir("maps_for");
	for (const char* name : { "Ground037_2K-JPG_Color.jpg", "Ground037_2K-JPG_NormalGL.jpg", "Ground037_2K-JPG_Roughness.jpg",
			 "rock_diff_2k.jpg", "rock_nor_gl_2k.png", "rock_arm_2k.jpg" }) {
		WriteText(dir / name, "x");
	}
	const assetimport::MaterialMaps ground = assetimport::MapsFor(dir / "Ground037_2K-JPG_Color.jpg");
	CHECK(ground.albedo == dir / "Ground037_2K-JPG_Color.jpg");
	CHECK(ground.normal == dir / "Ground037_2K-JPG_NormalGL.jpg");
	CHECK(ground.roughness == dir / "Ground037_2K-JPG_Roughness.jpg");
	const assetimport::MaterialMaps rock = assetimport::MapsFor(dir / "rock_diff_2k.jpg");
	CHECK(rock.normal == dir / "rock_nor_gl_2k.png");
	CHECK(rock.roughness.empty());
	CHECK(assetimport::MaterialName(dir / "Ground037_2K-JPG_Color.jpg") == "Ground037");
	CHECK(assetimport::MaterialName(dir / "forest_ground_01_diff_4k.png") == "Forest ground 01");
}
