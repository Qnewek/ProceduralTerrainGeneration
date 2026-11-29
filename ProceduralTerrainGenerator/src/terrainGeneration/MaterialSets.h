#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "glm/glm.hpp"

//One surface material of the terrain, as listed in a material set (res/textures/terrain_materials.json for the default set)
struct TerrainMaterial {
	std::string name;
	std::string asset;			//folder of its maps in the folder of the set
	float tileSize = 4.0f;		//world units covered by one repeat of the texture
	glm::vec3 fallbackColor = glm::vec3(0.5f);
	int cliffMaterial = -1;		//material that replaces this one on steep slopes; the material itself if none is given
	bool loaded = false;		//false if the textures were missing and the layer holds fallbackColor
	float grass = 0.0f;			//blades of grass on it, as a share of the grass density (GrassLayer); 0 = none
	glm::vec3 grassColor = glm::vec3(0.5f);	//fallbackColor unless given
};

//Material sets of the terrain: the default set (res/textures/terrain_materials.json, its maps in terrain/, and the optional
//terrain_materials.user.json appended to it) and the sets in res/textures/sets/<id>/set.json (maps in sets/<id>/<asset>/).
//Every set has its own list (at most 16); biomes, presets and the splat map name materials by their number in the active list,
//so a number past the list is drawn by the set's fallback material (Resolve). Also the resampling of the maps to one layer size.
//No OpenGL here.
namespace materialsets
{
	constexpr const char* defaultId = "default";
	//Most materials of a set (TerrainMaterials::maxMaterials = biome::maxMaterials)
	constexpr int maxMaterials = 16;
	//Layer size a set may ask for
	constexpr int minResolution = 16, maxResolution = 8192;

	struct Set {
		std::string id{};
		std::filesystem::path folder{};		//folder holding the material folders (assets)
		std::vector<TerrainMaterial> materials{};
		int fallback = 0;					//material drawn for numbers past the list
		int resolution = 0;					//layer size; 0 = the size of the first material that loads
	};

	//Reads a set: "default" = terrain_materials.json with terrain_materials.user.json appended (a user entry of a name already
	//listed replaces it); another id = sets/<id>/set.json. Cliff materials and the fallback are resolved by name: an unknown cliff
	//material = the material itself, an unknown fallback = material 0 (both logged)
	//@param texturesDir - res/textures
	//@return false and error if the file is missing or invalid (1 to 16 materials, unique names, tileSize > 0, resolution 16-8192)
	bool ReadSet(const std::filesystem::path& texturesDir, const std::string& id, Set& set, std::string& error);
	//"default", then the folders of sets/ holding set.json, sorted
	std::vector<std::string> ListSets(const std::filesystem::path& texturesDir);
	//Map file of a material: the first existing of <stem>.jpg, <stem>.jpeg, <stem>.png; empty if none
	std::filesystem::path MapFile(const std::filesystem::path& folder, const std::string& stem);
	//Material drawn for a number: the number itself in [0, count), else the fallback (clamped to the list); -1 (none) stays -1
	int Resolve(int material, int count, int fallback);
	//Square size x size copy of an image (rows of width * channels bytes): per axis an area average when shrinking,
	//bilinear with wrap-around (textures repeat) when growing; the same size is a copy
	std::vector<unsigned char> ResampleImage(const std::vector<unsigned char>& pixels, int width, int height, int channels, int size);
}
