#include "MaterialSets.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

namespace materialsets
{
	namespace {
		//A material as listed, with its cliff material still a name
		struct Listed {
			TerrainMaterial material;
			std::string cliffName;
		};

		nlohmann::json ReadJson(const std::filesystem::path& file)
		{
			std::ifstream in(file);
			if (!in) {
				throw std::runtime_error("cannot open " + file.string());
			}
			return nlohmann::json::parse(in);
		}

		glm::vec3 ReadColor(const nlohmann::json& item, const char* key, glm::vec3 otherwise)
		{
			if (!item.contains(key)) {
				return otherwise;
			}
			const std::vector<float> c = item.at(key).get<std::vector<float>>();
			return c.size() == 3 ? glm::vec3(c[0], c[1], c[2]) : otherwise;
		}

		std::vector<Listed> ReadEntries(const nlohmann::json& json)
		{
			std::vector<Listed> entries;
			for (const nlohmann::json& item : json.at("materials")) {
				Listed e;
				TerrainMaterial& m = e.material;
				m.name = item.at("name").get<std::string>();
				m.asset = item.at("asset").get<std::string>();
				m.tileSize = item.value("tileSize", m.tileSize);
				m.fallbackColor = ReadColor(item, "fallbackColor", m.fallbackColor);
				m.grass = std::clamp(item.value("grass", 0.0f), 0.0f, 1.0f);
				m.grassColor = ReadColor(item, "grassColor", m.fallbackColor);
				e.cliffName = item.value("cliffMaterial", std::string());
				if (m.name.empty() || m.asset.empty()) {
					throw std::runtime_error("a material needs a name and an asset");
				}
				if (!(m.tileSize > 0.0f) || !std::isfinite(m.tileSize)) {
					throw std::runtime_error("material " + m.name + " needs a tileSize above 0");
				}
				entries.push_back(std::move(e));
			}
			return entries;
		}

		int IndexOf(const std::vector<Listed>& list, const std::string& name)
		{
			for (size_t i = 0; i < list.size(); i++) {
				if (list[i].material.name == name) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		//Source texels and their weights of every destination texel along one axis
		std::vector<std::vector<std::pair<int, float>>> AxisWeights(int source, int size)
		{
			std::vector<std::vector<std::pair<int, float>>> weights(size);
			const double ratio = static_cast<double>(source) / size;
			for (int d = 0; d < size; d++) {
				if (source > size) {
					//Area average of the footprint
					const double start = d * ratio, end = (d + 1) * ratio;
					for (int i = static_cast<int>(std::floor(start)); i < std::min(source, static_cast<int>(std::ceil(end))); i++) {
						const double w = std::min(end, i + 1.0) - std::max(start, static_cast<double>(i));
						if (w > 0.0) {
							weights[d].emplace_back(i, static_cast<float>(w / ratio));
						}
					}
				}
				else {
					//Bilinear between texel centres, wrapping around
					const double u = (d + 0.5) * ratio - 0.5;
					const int i0 = static_cast<int>(std::floor(u));
					const float t = static_cast<float>(u - i0);
					auto wrap = [source](int i) { return ((i % source) + source) % source; };
					weights[d].emplace_back(wrap(i0), 1.0f - t);
					weights[d].emplace_back(wrap(i0 + 1), t);
				}
			}
			return weights;
		}
	}

	bool ReadSet(const std::filesystem::path& texturesDir, const std::string& id, Set& set, std::string& error)
	{
		const bool isDefault = id == defaultId;
		const std::filesystem::path file = isDefault ? texturesDir / "terrain_materials.json" : texturesDir / "sets" / id / "set.json";
		std::filesystem::path currentFile = file;
		try {
			auto checkUnique = [](const std::vector<Listed>& entries) {
				std::set<std::string> names;
				for (const Listed& e : entries) {
					if (!names.insert(e.material.name).second) {
						throw std::runtime_error("material \"" + e.material.name + "\" is listed twice");
					}
				}
			};
			const nlohmann::json json = ReadJson(file);
			std::vector<Listed> list = ReadEntries(json);
			checkUnique(list);
			const std::filesystem::path userFile = texturesDir / "terrain_materials.user.json";
			if (isDefault && std::filesystem::exists(userFile)) {
				currentFile = userFile;
				std::vector<Listed> added = ReadEntries(ReadJson(userFile));
				checkUnique(added);
				for (Listed& user : added) {
					const int found = IndexOf(list, user.material.name);
					if (found >= 0) {
						list[found] = std::move(user);
					}
					else {
						list.push_back(std::move(user));
					}
				}
				currentFile = file;
			}
			if (list.empty() || static_cast<int>(list.size()) > maxMaterials) {
				throw std::runtime_error("a set needs 1 to " + std::to_string(maxMaterials) + " materials, has " + std::to_string(list.size()));
			}

			Set read;
			read.id = id;
			read.folder = isDefault ? texturesDir / "terrain" : texturesDir / "sets" / id;
			if (json.contains("resolution")) {
				const nlohmann::json& r = json.at("resolution");
				if (!r.is_number_integer() || r.get<int>() < minResolution || r.get<int>() > maxResolution) {
					throw std::runtime_error("resolution must be a whole number from " + std::to_string(minResolution) + " to "
						+ std::to_string(maxResolution));
				}
				read.resolution = r.get<int>();
			}
			for (size_t i = 0; i < list.size(); i++) {
				TerrainMaterial m = list[i].material;
				m.cliffMaterial = static_cast<int>(i);
				if (!list[i].cliffName.empty()) {
					const int cliff = IndexOf(list, list[i].cliffName);
					if (cliff < 0) {
						std::cout << "[LOG] MaterialSets: " << m.name << " has an unknown cliff material \"" << list[i].cliffName << "\", ignored" << std::endl;
					}
					else {
						m.cliffMaterial = cliff;
					}
				}
				read.materials.push_back(std::move(m));
			}
			const std::string fallback = json.value("fallback", std::string());
			read.fallback = std::max(0, IndexOf(list, fallback));
			if (!fallback.empty() && IndexOf(list, fallback) < 0) {
				std::cout << "[LOG] MaterialSets: set " << id << ": the fallback \"" << fallback << "\" is not in the set, material 0 is used" << std::endl;
			}
			set = std::move(read);
			return true;
		}
		catch (const std::exception& e) {
			error = currentFile.string() + ": " + e.what();
			return false;
		}
	}

	std::vector<std::string> ListSets(const std::filesystem::path& texturesDir)
	{
		std::vector<std::string> ids;
		std::error_code ec;
		for (std::filesystem::directory_iterator it(texturesDir / "sets", ec), end; !ec && it != end; it.increment(ec)) {
			std::error_code fileError;
			if (it->is_directory(fileError) && std::filesystem::exists(it->path() / "set.json", fileError)) {
				const std::string id = it->path().filename().string();
				if (id != defaultId) {
					ids.push_back(id);
				}
			}
		}
		std::sort(ids.begin(), ids.end());
		ids.insert(ids.begin(), defaultId);
		return ids;
	}

	std::filesystem::path MapFile(const std::filesystem::path& folder, const std::string& stem)
	{
		for (const char* extension : { ".jpg", ".jpeg", ".png" }) {
			const std::filesystem::path file = folder / (stem + extension);
			std::error_code ec;
			if (std::filesystem::is_regular_file(file, ec)) {
				return file;
			}
		}
		return {};
	}

	int Resolve(int material, int count, int fallback)
	{
		if (material < 0) {
			return -1;
		}
		return material < count ? material : std::clamp(fallback, 0, std::max(0, count - 1));
	}

	std::vector<unsigned char> ResampleImage(const std::vector<unsigned char>& pixels, int width, int height, int channels, int size)
	{
		if (width == size && height == size) {
			return pixels;
		}
		//Along X into size x height, then along Y into size x size
		const auto across = AxisWeights(width, size);
		std::vector<float> rows(static_cast<size_t>(size) * height * channels, 0.0f);
		for (int y = 0; y < height; y++) {
			for (int x = 0; x < size; x++) {
				float* out = &rows[(static_cast<size_t>(y) * size + x) * channels];
				for (const auto& [i, w] : across[x]) {
					const unsigned char* in = &pixels[(static_cast<size_t>(y) * width + i) * channels];
					for (int c = 0; c < channels; c++) {
						out[c] += w * in[c];
					}
				}
			}
		}
		const auto down = AxisWeights(height, size);
		std::vector<unsigned char> result(static_cast<size_t>(size) * size * channels);
		std::vector<float> sum(channels);
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				std::fill(sum.begin(), sum.end(), 0.0f);
				for (const auto& [j, w] : down[y]) {
					const float* in = &rows[(static_cast<size_t>(j) * size + x) * channels];
					for (int c = 0; c < channels; c++) {
						sum[c] += w * in[c];
					}
				}
				unsigned char* out = &result[(static_cast<size_t>(y) * size + x) * channels];
				for (int c = 0; c < channels; c++) {
					out[c] = static_cast<unsigned char>(std::clamp(sum[c] + 0.5f, 0.0f, 255.0f));
				}
			}
		}
		return result;
	}
}
