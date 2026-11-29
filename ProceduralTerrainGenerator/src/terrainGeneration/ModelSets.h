#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

//Model sets of the vegetation: the default set (res/vegetation/vegetation_models.json, its models in models/, and the optional
//vegetation_models.user.json appended to it) and the sets in res/vegetation/sets/<id>/set.json (models in sets/<id>/models/).
//A set replaces the model list; models are matched by name, so a name the active set lacks is drawn by the set's stand-in of its
//kind (fallback). Also the file of the active sets (settings/assets.json). No OpenGL here.
namespace modelsets
{
	constexpr const char* defaultId = "default";

	//A model of a set, as listed in its JSON
	struct Entry {
		std::string name{}, asset{}, kind = "tree";
		std::vector<uint32_t> lods{};		//triangles of the levels of detail, nearest first (the set's lodTriangles of the kind unless given)
		float scale = 1.0f;					//multiplies the model as loaded (glTF metres)
	};

	struct Set {
		std::string id{};
		std::filesystem::path folder{};		//folder holding models/
		std::vector<Entry> models{};
		std::map<std::string, std::string> fallback{};	//kind -> name of the model standing in for missing names of that kind
	};

	//Reads a set: "default" = vegetation_models.json with vegetation_models.user.json appended (a user entry of a name already
	//listed replaces it); another id = sets/<id>/set.json
	//@param vegetationDir - res/vegetation
	//@return false and error if the file is missing or invalid (no models, duplicate names, scale <= 0, no levels of detail for a model)
	bool ReadSet(const std::filesystem::path& vegetationDir, const std::string& id, Set& set, std::string& error);
	//"default", then the folders of sets/ holding set.json, sorted
	std::vector<std::string> ListSets(const std::filesystem::path& vegetationDir);
	//Kind of every name of every set (default set first: the first set listing a name decides); unreadable sets are skipped
	std::unordered_map<std::string, std::string> KnownKinds(const std::filesystem::path& vegetationDir);
	//Per model of the active set, the known names it stands in for: names the set lacks of a kind whose fallback is that model, sorted
	std::vector<std::vector<std::string>> StandInAliases(const Set& active, const std::unordered_map<std::string, std::string>& known);

	//glTF file of a model: <folder>/models/<asset>/<asset>.gltf, or .glb when only that exists
	std::filesystem::path SourceFile(const Set& set, const Entry& entry);
	//Cache of its levels of detail: cache/<asset>.mesh for the default set, cache/<id>/<asset>.mesh for the others
	std::filesystem::path CacheFile(const std::filesystem::path& vegetationDir, const Set& set, const Entry& entry);
	//Name of its file in the export pack (vegetation/<name>.glb): the asset for the default set, <id>_<asset> for the others
	std::string ExportAsset(const Set& set, const Entry& entry);

	//File of the active sets, relative to the working directory (like presets/)
	constexpr const char* settingsFile = "settings/assets.json";
	//Active sets, kept in settingsFile
	struct Settings {
		std::string modelSet = defaultId;
		std::string textureSet = defaultId;
	};
	//Missing or damaged file = defaults
	Settings ReadSettings(const std::filesystem::path& file);
	bool WriteSettings(const std::filesystem::path& file, const Settings& settings, std::string& error);
}
