#include "ModelSets.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "FileIO.h"

namespace modelsets
{
	namespace {
		constexpr size_t maxLevels = 8;

		nlohmann::json ReadJson(const std::filesystem::path& file)
		{
			std::ifstream in(file);
			if (!in) {
				throw std::runtime_error("cannot open " + file.string());
			}
			return nlohmann::json::parse(in);
		}

		//Entries of the "models" array; levels of detail of the kind from lodTriangles when an entry has none
		std::vector<Entry> ReadEntries(const nlohmann::json& json, const nlohmann::json& lodTriangles)
		{
			std::vector<Entry> entries;
			for (const nlohmann::json& item : json.at("models")) {
				Entry entry;
				entry.name = item.at("name").get<std::string>();
				entry.asset = item.at("asset").get<std::string>();
				entry.kind = item.value("kind", entry.kind);
				entry.scale = item.value("scale", entry.scale);
				if (item.contains("lods")) {
					entry.lods = item.at("lods").get<std::vector<uint32_t>>();
				}
				else if (lodTriangles.is_object() && lodTriangles.contains(entry.kind)) {
					entry.lods = lodTriangles.at(entry.kind).get<std::vector<uint32_t>>();
				}
				if (entry.name.empty() || entry.asset.empty()) {
					throw std::runtime_error("a model needs a name and an asset");
				}
				if (entry.lods.empty() || entry.lods.size() > maxLevels) {
					throw std::runtime_error(entry.name + " needs 1 to 8 levels of detail");
				}
				if (!(entry.scale > 0.0f) || !std::isfinite(entry.scale)) {
					throw std::runtime_error(entry.name + " needs a scale above 0");
				}
				entries.push_back(std::move(entry));
			}
			return entries;
		}

		void CheckUnique(const std::vector<Entry>& entries)
		{
			std::set<std::string> names;
			for (const Entry& e : entries) {
				if (!names.insert(e.name).second) {
					throw std::runtime_error("model \"" + e.name + "\" is listed twice");
				}
			}
		}
	}

	bool ReadSet(const std::filesystem::path& vegetationDir, const std::string& id, Set& set, std::string& error)
	{
		const bool isDefault = id == defaultId;
		const std::filesystem::path file = isDefault ? vegetationDir / "vegetation_models.json" : vegetationDir / "sets" / id / "set.json";
		std::filesystem::path currentFile = file;
		try {
			const nlohmann::json json = ReadJson(file);
			const nlohmann::json lodTriangles = json.value("lodTriangles", nlohmann::json::object());
			Set read;
			read.id = id;
			read.folder = isDefault ? vegetationDir : vegetationDir / "sets" / id;
			read.models = ReadEntries(json, lodTriangles);
			if (read.models.empty()) {
				throw std::runtime_error("a set needs at least one model");
			}
			CheckUnique(read.models);
			if (json.contains("fallback")) {
				read.fallback = json.at("fallback").get<std::map<std::string, std::string>>();
			}
			const std::filesystem::path userFile = vegetationDir / "vegetation_models.user.json";
			if (isDefault && std::filesystem::exists(userFile)) {
				currentFile = userFile;
				const nlohmann::json user = ReadJson(userFile);
				std::vector<Entry> added = ReadEntries(user, user.value("lodTriangles", lodTriangles));
				CheckUnique(added);
				for (Entry& entry : added) {
					const auto same = std::find_if(read.models.begin(), read.models.end(), [&](const Entry& e) { return e.name == entry.name; });
					if (same != read.models.end()) {
						*same = std::move(entry);
					}
					else {
						read.models.push_back(std::move(entry));
					}
				}
			}
			set = std::move(read);
			return true;
		}
		catch (const std::exception& e) {
			error = currentFile.string() + ": " + e.what();
			return false;
		}
	}

	std::vector<std::string> ListSets(const std::filesystem::path& vegetationDir)
	{
		std::vector<std::string> ids;
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(vegetationDir / "sets", ec)) {
			if (entry.is_directory() && std::filesystem::exists(entry.path() / "set.json")) {
				const std::string id = entry.path().filename().string();
				if (id != defaultId) {
					ids.push_back(id);
				}
			}
		}
		std::sort(ids.begin(), ids.end());
		ids.insert(ids.begin(), defaultId);
		return ids;
	}

	std::unordered_map<std::string, std::string> KnownKinds(const std::filesystem::path& vegetationDir)
	{
		std::unordered_map<std::string, std::string> kinds;
		for (const std::string& id : ListSets(vegetationDir)) {
			Set set;
			std::string error;
			if (!ReadSet(vegetationDir, id, set, error)) {
				continue;
			}
			for (const Entry& e : set.models) {
				kinds.emplace(e.name, e.kind);
			}
		}
		return kinds;
	}

	std::vector<std::vector<std::string>> StandInAliases(const Set& active, const std::unordered_map<std::string, std::string>& known)
	{
		std::vector<std::vector<std::string>> aliases(active.models.size());
		std::set<std::string> own;
		for (const Entry& e : active.models) {
			own.insert(e.name);
		}
		for (const auto& [name, kind] : known) {
			if (own.count(name)) {
				continue;
			}
			const auto fallback = active.fallback.find(kind);
			if (fallback == active.fallback.end()) {
				continue;
			}
			for (size_t m = 0; m < active.models.size(); m++) {
				if (active.models[m].name == fallback->second) {
					aliases[m].push_back(name);
					break;
				}
			}
		}
		for (std::vector<std::string>& list : aliases) {
			std::sort(list.begin(), list.end());
		}
		return aliases;
	}

	std::filesystem::path SourceFile(const Set& set, const Entry& entry)
	{
		const std::filesystem::path folder = set.folder / "models" / entry.asset;
		const std::filesystem::path gltf = folder / (entry.asset + ".gltf");
		const std::filesystem::path glb = folder / (entry.asset + ".glb");
		return !std::filesystem::exists(gltf) && std::filesystem::exists(glb) ? glb : gltf;
	}

	std::filesystem::path CacheFile(const std::filesystem::path& vegetationDir, const Set& set, const Entry& entry)
	{
		const std::filesystem::path cache = vegetationDir / "cache";
		return set.id == defaultId ? cache / (entry.asset + ".mesh") : cache / set.id / (entry.asset + ".mesh");
	}

	std::string ExportAsset(const Set& set, const Entry& entry)
	{
		return set.id == defaultId ? entry.asset : set.id + "_" + entry.asset;
	}

	Settings ReadSettings(const std::filesystem::path& file)
	{
		Settings settings;
		if (!std::filesystem::exists(file)) {
			return settings;
		}
		try {
			const nlohmann::json json = ReadJson(file);
			settings.modelSet = json.value("modelSet", settings.modelSet);
			settings.textureSet = json.value("textureSet", settings.textureSet);
		}
		catch (const std::exception& e) {
			std::cout << "[LOG] Asset settings: " << file.string() << ": " << e.what() << ", default sets used" << std::endl;
			return Settings{};
		}
		return settings;
	}

	bool WriteSettings(const std::filesystem::path& file, const Settings& settings, std::string& error)
	{
		const nlohmann::json json = { { "modelSet", settings.modelSet }, { "textureSet", settings.textureSet } };
		const std::string text = json.dump(2) + "\n";
		return WriteFileAtomic(file, text.data(), text.size(), error);
	}
}
