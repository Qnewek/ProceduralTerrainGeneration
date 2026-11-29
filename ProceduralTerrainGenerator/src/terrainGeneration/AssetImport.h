#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "glm/glm.hpp"

#include "MaterialSets.h"
#include "ModelSets.h"

//Adding models and materials to sets from the UI: safe folder names, copying a glTF with the files it references or the maps of a material
//under normalized names, recognizing map kinds by file name (ambientCG / Poly Haven naming), entries appended to the set lists (the default
//sets get *.user.json files, so the files of the repository never change) and whole new sets written from a folder. No OpenGL here.
namespace assetimport
{
	//Folder name from a file stem: lowercase, every run of characters outside [a-z0-9] one '_', no '_' at the ends, "asset" if nothing
	//is left; name_2, name_3... while parent / name exists
	std::string AssetName(const std::string& stem, const std::filesystem::path& parent);
	//Set id from text, sanitized like AssetName; may be empty
	std::string SetId(const std::string& text);
	//Readable name from a file stem: "tree_small_02" -> "Tree small 02"
	std::string DisplayName(const std::string& stem);

	//Buffers and images of a glTF referenced by file (data: URIs skipped), relative to its folder, URIs percent-decoded
	//@return false if the file cannot be parsed or a URI is absolute or leaves the folder (..)
	bool ReferencedFiles(const std::filesystem::path& gltf, std::vector<std::filesystem::path>& relative, std::string& error);
	//Copies a model into modelsFolder/asset/: a .glb as asset.glb, a .gltf as asset.gltf with every file it references at its relative path
	//@return false (and nothing left in modelsFolder/asset) if a file is missing or cannot be copied
	bool CopyModel(const std::filesystem::path& source, const std::filesystem::path& modelsFolder, const std::string& asset, std::string& error);

	enum class MapKind { NONE, ALBEDO, NORMAL, NORMAL_DX, ROUGHNESS, AO, HEIGHT };
	//Kind of a texture map by its file name (jpg, jpeg or png): tokens of the stem split on _ - . and spaces
	MapKind Classify(const std::filesystem::path& file);

	struct MaterialMaps {
		std::filesystem::path albedo{}, normal{}, roughness{}, ao{}, height{};
		bool normalIsDirectX = false;		//only a DirectX normal map was found (its green channel is inverted)
	};
	//Maps among the files directly in a folder, by name order; an OpenGL normal map wins over a DirectX one
	MaterialMaps FindMaps(const std::filesystem::path& folder);
	//Maps of the material of a chosen albedo: files of its folder whose stems without map, size (2k) and format tokens equal its own,
	//so a folder holding several downloads gives the maps of that one
	MaterialMaps MapsFor(const std::filesystem::path& albedo);
	//Name of the material of an albedo from its stem without map, size and format tokens: "forest_ground_01_diff_4k" -> "Forest ground 01"
	std::string MaterialName(const std::filesystem::path& albedo);
	//Copies the maps into setFolder/asset/ as albedo, normal, roughness, ao and height with their own extensions
	//@return false (and nothing left) without an albedo or if a copy fails
	bool CopyMaterial(const MaterialMaps& maps, const std::filesystem::path& setFolder, const std::string& asset, std::string& error);
	//Mean color of an image, RGB in [0, 1]
	//@return false if it cannot be decoded
	bool AverageColor(const std::filesystem::path& image, glm::vec3& color);

	//File a new model of a set is listed in: vegetation_models.user.json for the default set, sets/<id>/set.json for the others
	std::filesystem::path ModelListFile(const std::filesystem::path& vegetationDir, const std::string& setId);
	//File a new material of a set is listed in: terrain_materials.user.json for the default set, sets/<id>/set.json for the others
	std::filesystem::path MaterialListFile(const std::filesystem::path& texturesDir, const std::string& setId);
	//Appends a model to a list file (created as { "models": [] } when missing; other keys kept)
	//@param replace - true replaces an existing entry of the same name (used for vegetation_models.user.json)
	//@return false if the file already lists the name (when !replace) or cannot be written
	bool AppendModel(const std::filesystem::path& listFile, const modelsets::Entry& entry, std::string& error, bool replace = false);
	//Appends a material to a list file (created when missing)
	//@param cliffName - name of its cliff material, empty = none
	//@param replace - true replaces an existing entry of the same name (used for terrain_materials.user.json)
	//@return false if the file already lists the name (when !replace) or 16 materials, or cannot be written
	bool AppendMaterial(const std::filesystem::path& listFile, const TerrainMaterial& material, const std::string& cliffName, std::string& error,
		bool replace = false);

	//A model found in a folder, as the new set table edits it
	struct ModelRow {
		std::filesystem::path file{};
		std::string name{}, kind = "tree";
		float scale = 1.0f;
		bool include = true;
	};
	//A material folder found in a folder
	struct MaterialRow {
		std::filesystem::path folder{};
		MaterialMaps maps{};
		std::string name{};
		float tileSize = 4.0f;
		bool include = true;
	};
	//.gltf and .glb files in a folder and its direct subfolders, sorted; names from the stems
	std::vector<ModelRow> ScanModels(const std::filesystem::path& folder);
	//The folder itself and its direct subfolders that hold an albedo map, sorted; names from the folder names
	std::vector<MaterialRow> ScanMaterials(const std::filesystem::path& folder);
	//New model set res/vegetation/sets/<id>/ from the included rows: models copied, set.json with the levels of detail of the default set
	//@param fallback - kind -> name of its stand-in
	//@return false (and nothing left) for an empty, "default" or existing id, no included row, a repeated name or a failed copy
	bool WriteModelSet(const std::filesystem::path& vegetationDir, const std::string& id, const std::vector<ModelRow>& rows,
		const std::map<std::string, std::string>& fallback, std::string& error);
	//New texture set res/textures/sets/<id>/ from the included rows (at most 16): maps copied, colors from the albedos
	//@param resolution - layer size, 0 = not written (the size of the first material)
	bool WriteMaterialSet(const std::filesystem::path& texturesDir, const std::string& id, const std::vector<MaterialRow>& rows,
		const std::string& fallbackName, int resolution, std::string& error);
}
