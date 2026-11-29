#include "AssetImport.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <system_error>

#include <cgltf.h>
#include <nlohmann/json.hpp>
#include "stb_image.h"

#include "FileIO.h"
#include "VegetationMesh.h"

namespace assetimport
{
	namespace {
		//Levels of detail of a new model set: those of the default set (res/vegetation/vegetation_models.json)
		const nlohmann::json defaultLodTriangles = {
			{ "tree", { 150000, 30000, 6000 } },
			{ "shrub", { 4000, 1000, 250 } },
			{ "rock", { 4000, 1000, 250 } },
		};

		std::string Lower(std::string text)
		{
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		std::string Sanitize(const std::string& text)
		{
			std::string out;
			bool gap = false;
			for (unsigned char c : text) {
				if (std::isalnum(c) && c < 128) {
					if (gap && !out.empty()) {
						out += '_';
					}
					out += static_cast<char>(std::tolower(c));
					gap = false;
				}
				else {
					gap = true;
				}
			}
			return out;
		}

		std::filesystem::path FromUtf8(const std::string& text)
		{
			return std::filesystem::path(std::u8string(text.begin(), text.end()));
		}

		//path::string() converts to the ANSI code page and throws on characters it lacks
		std::string Utf8(const std::filesystem::path& path)
		{
			const std::u8string text = path.u8string();
			return std::string(text.begin(), text.end());
		}

		std::string Extension(const std::filesystem::path& file)
		{
			return Lower(Utf8(file.extension()));
		}

		bool IsImage(const std::filesystem::path& file)
		{
			const std::string e = Extension(file);
			return e == ".jpg" || e == ".jpeg" || e == ".png";
		}

		//Words of map file names (ambientCG, Poly Haven and the usual names)
		const std::initializer_list<const char*> normalWords = { "normal", "normalgl", "normaldx", "nor", "nrm" };
		const std::initializer_list<const char*> roughnessWords = { "rough", "roughness" };
		const std::initializer_list<const char*> aoWords = { "ao", "ambientocclusion", "occlusion" };
		const std::initializer_list<const char*> heightWords = { "height", "disp", "displacement" };
		const std::initializer_list<const char*> albedoWords = { "albedo", "basecolor", "color", "col", "diff", "diffuse" };
		//Words that are not part of a material's name: normal map conventions and file formats
		const std::initializer_list<const char*> otherWords = { "gl", "dx", "jpg", "jpeg", "png" };

		//Lowercase tokens of a file stem split on _ - . and spaces
		std::vector<std::string> Tokens(const std::filesystem::path& file)
		{
			std::vector<std::string> tokens;
			std::string token;
			for (char c : Lower(Utf8(file.stem())) + "_") {
				if (c == '_' || c == '-' || c == '.' || c == ' ') {
					if (!token.empty()) {
						tokens.push_back(token);
					}
					token.clear();
				}
				else {
					token += c;
				}
			}
			return tokens;
		}

		//A size token such as 1k, 2K, 4k
		bool IsSize(const std::string& token)
		{
			return token.size() >= 2 && token.back() == 'k'
				&& std::all_of(token.begin(), token.end() - 1, [](unsigned char c) { return std::isdigit(c); });
		}

		//Stem tokens without map, size and format words, joined by '_': the same for every map of one material
		std::string MaterialKey(const std::filesystem::path& file)
		{
			std::string key;
			for (const std::string& token : Tokens(file)) {
				bool skip = IsSize(token);
				for (const std::initializer_list<const char*>* words : { &normalWords, &roughnessWords, &aoWords, &heightWords, &albedoWords, &otherWords }) {
					skip = skip || std::any_of(words->begin(), words->end(), [&](const char* w) { return token == w; });
				}
				if (!skip) {
					key += (key.empty() ? "" : "_") + token;
				}
			}
			return key;
		}

		bool IsModel(const std::filesystem::path& file)
		{
			const std::string e = Extension(file);
			return e == ".gltf" || e == ".glb";
		}

		//Regular files directly in a folder, sorted
		std::vector<std::filesystem::path> Files(const std::filesystem::path& folder)
		{
			std::vector<std::filesystem::path> files;
			std::error_code ec;
			for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
				std::error_code fileError;
				if (it->is_regular_file(fileError)) {
					files.push_back(it->path());
				}
			}
			std::sort(files.begin(), files.end());
			return files;
		}

		std::vector<std::filesystem::path> Subfolders(const std::filesystem::path& folder)
		{
			std::vector<std::filesystem::path> folders;
			std::error_code ec;
			for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
				std::error_code fileError;
				if (it->is_directory(fileError)) {
					folders.push_back(it->path());
				}
			}
			std::sort(folders.begin(), folders.end());
			return folders;
		}

		void Copy(const std::filesystem::path& from, const std::filesystem::path& to)
		{
			std::filesystem::create_directories(to.parent_path());
			if (!std::filesystem::copy_file(from, to)) {
				throw std::runtime_error("cannot copy " + Utf8(from));
			}
		}

		nlohmann::json ReadOrMake(const std::filesystem::path& file, const char* listKey)
		{
			if (!std::filesystem::exists(file)) {
				return { { listKey, nlohmann::json::array() } };
			}
			std::ifstream in(file);
			nlohmann::json json = nlohmann::json::parse(in);
			if (!json.contains(listKey)) {
				json[listKey] = nlohmann::json::array();
			}
			return json;
		}

		bool WriteJson(const std::filesystem::path& file, const nlohmann::json& json, std::string& error)
		{
			const std::string text = json.dump(2) + "\n";
			return WriteFileAtomic(file, text.data(), text.size(), error);
		}

		nlohmann::json::iterator FindByName(nlohmann::json& list, const std::string& name)
		{
			return std::find_if(list.begin(), list.end(), [&](const nlohmann::json& item) { return item.value("name", std::string()) == name; });
		}

		nlohmann::json Color(glm::vec3 c)
		{
			return { c.r, c.g, c.b };
		}

		//An id for a new set: sanitized, not "default", not an existing folder of sets/
		void CheckNewSet(const std::filesystem::path& setsDir, const std::string& id)
		{
			if (id.empty() || id != SetId(id)) {
				throw std::runtime_error("the set id must be letters, digits and _");
			}
			if (id == modelsets::defaultId) {
				throw std::runtime_error("\"default\" is the name of the default set");
			}
			if (std::filesystem::exists(setsDir / id)) {
				throw std::runtime_error("a set \"" + id + "\" already exists");
			}
		}

		template<typename Row>
		std::vector<const Row*> Included(const std::vector<Row>& rows)
		{
			std::vector<const Row*> included;
			std::set<std::string> names;
			for (const Row& row : rows) {
				if (!row.include) {
					continue;
				}
				if (row.name.empty()) {
					throw std::runtime_error("every included row needs a name");
				}
				if (!names.insert(row.name).second) {
					throw std::runtime_error("the name \"" + row.name + "\" is used twice");
				}
				included.push_back(&row);
			}
			if (included.empty()) {
				throw std::runtime_error("no row is included");
			}
			return included;
		}
	}

	std::string AssetName(const std::string& stem, const std::filesystem::path& parent)
	{
		std::string base = Sanitize(stem);
		if (base.empty()) {
			base = "asset";
		}
		std::string name = base;
		for (int i = 2; std::filesystem::exists(parent / name); i++) {
			name = base + "_" + std::to_string(i);
		}
		return name;
	}

	std::string SetId(const std::string& text)
	{
		return Sanitize(text);
	}

	std::string DisplayName(const std::string& stem)
	{
		std::string name = stem;
		std::replace_if(name.begin(), name.end(), [](char c) { return c == '_' || c == '-'; }, ' ');
		if (!name.empty()) {
			name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
		}
		return name;
	}

	bool ReferencedFiles(const std::filesystem::path& gltf, std::vector<std::filesystem::path>& relative, std::string& error)
	{
		relative.clear();
		//Parsed from memory: cgltf opens files with fopen, which on Windows cannot open every path
		std::ifstream in(gltf, std::ios::binary);
		std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
		cgltf_options options{};
		cgltf_data* data = nullptr;
		if (!in.is_open()) {
			error = "cannot read " + Utf8(gltf);
			return false;
		}
		cgltf_result parsed = cgltf_parse(&options, bytes.data(), bytes.size(), &data);
		if (parsed == cgltf_result_invalid_gltf && vegetation::RepairSceneRoots(bytes)) {
			parsed = cgltf_parse(&options, bytes.data(), bytes.size(), &data);
		}
		if (parsed != cgltf_result_success) {
			error = "cannot read " + Utf8(gltf);
			return false;
		}
		std::vector<std::string> uris;
		for (cgltf_size i = 0; i < data->buffers_count; i++) {
			if (data->buffers[i].uri) {
				uris.emplace_back(data->buffers[i].uri);
			}
		}
		for (cgltf_size i = 0; i < data->images_count; i++) {
			if (data->images[i].uri) {
				uris.emplace_back(data->images[i].uri);
			}
		}
		cgltf_free(data);
		for (std::string uri : uris) {
			if (uri.rfind("data:", 0) == 0) {
				continue;
			}
			cgltf_decode_uri(uri.data());
			uri.resize(std::char_traits<char>::length(uri.c_str()));
			//Normal form, so "a.png" and "./a.png" are one file (copied once)
			const std::filesystem::path file = FromUtf8(uri).lexically_normal();
			const bool leaves = std::any_of(file.begin(), file.end(), [](const std::filesystem::path& part) { return part == ".."; });
			if (file.has_root_name() || file.has_root_directory() || leaves) {
				error = Utf8(gltf.filename()) + " refers to " + uri + " outside its folder";
				relative.clear();
				return false;
			}
			if (std::find(relative.begin(), relative.end(), file) == relative.end()) {
				relative.push_back(file);
			}
		}
		return true;
	}

	bool CopyModel(const std::filesystem::path& source, const std::filesystem::path& modelsFolder, const std::string& asset, std::string& error)
	{
		const std::filesystem::path target = modelsFolder / asset;
		if (std::filesystem::exists(target)) {
			error = Utf8(target) + " already exists";
			return false;
		}
		const std::string ext = Extension(source);
		if (ext != ".gltf" && ext != ".glb") {
			error = "expected a .gltf or .glb file";
			return false;
		}
		std::vector<std::filesystem::path> files;
		const bool gltf = ext == ".gltf";
		if (gltf && !ReferencedFiles(source, files, error)) {
			return false;
		}
		try {
			std::filesystem::create_directories(target);
			Copy(source, target / (asset + (gltf ? ".gltf" : ".glb")));
			for (const std::filesystem::path& file : files) {
				const std::filesystem::path from = source.parent_path() / file;
				if (!std::filesystem::exists(from)) {
					throw std::runtime_error(Utf8(source.filename()) + " needs " + Utf8(file) + ", which is missing");
				}
				Copy(from, target / file);
			}
			return true;
		}
		catch (const std::exception& e) {
			error = e.what();
			std::error_code ec;
			std::filesystem::remove_all(target, ec);
			return false;
		}
	}

	MapKind Classify(const std::filesystem::path& file)
	{
		if (!IsImage(file)) {
			return MapKind::NONE;
		}
		const std::vector<std::string> tokens = Tokens(file);
		auto any = [&](std::initializer_list<const char*> words) {
			return std::any_of(words.begin(), words.end(), [&](const char* w) { return std::find(tokens.begin(), tokens.end(), w) != tokens.end(); });
		};
		if (any(normalWords)) {
			return any({ "normaldx", "dx" }) ? MapKind::NORMAL_DX : MapKind::NORMAL;
		}
		if (any(roughnessWords)) {
			return MapKind::ROUGHNESS;
		}
		if (any(aoWords)) {
			return MapKind::AO;
		}
		if (any(heightWords)) {
			return MapKind::HEIGHT;
		}
		if (any(albedoWords)) {
			return MapKind::ALBEDO;
		}
		return MapKind::NONE;
	}

	//First map of each kind among files in name order; an OpenGL normal map wins over a DirectX one
	static MaterialMaps MapsAmong(const std::vector<std::filesystem::path>& files)
	{
		MaterialMaps maps;
		auto first = [](std::filesystem::path& slot, const std::filesystem::path& file) {
			if (slot.empty()) {
				slot = file;
			}
		};
		for (const std::filesystem::path& file : files) {
			switch (Classify(file)) {
			case MapKind::ALBEDO: first(maps.albedo, file); break;
			case MapKind::ROUGHNESS: first(maps.roughness, file); break;
			case MapKind::AO: first(maps.ao, file); break;
			case MapKind::HEIGHT: first(maps.height, file); break;
			case MapKind::NORMAL:
				if (maps.normal.empty() || maps.normalIsDirectX) {
					maps.normal = file;
					maps.normalIsDirectX = false;
				}
				break;
			case MapKind::NORMAL_DX:
				if (maps.normal.empty()) {
					maps.normal = file;
					maps.normalIsDirectX = true;
				}
				break;
			case MapKind::NONE: break;
			}
		}
		return maps;
	}

	MaterialMaps FindMaps(const std::filesystem::path& folder)
	{
		return MapsAmong(Files(folder));
	}

	MaterialMaps MapsFor(const std::filesystem::path& albedo)
	{
		const std::string key = MaterialKey(albedo);
		std::vector<std::filesystem::path> files;
		for (const std::filesystem::path& file : Files(albedo.parent_path())) {
			if (MaterialKey(file) == key) {
				files.push_back(file);
			}
		}
		MaterialMaps maps = MapsAmong(files);
		maps.albedo = albedo;
		return maps;
	}

	std::string MaterialName(const std::filesystem::path& albedo)
	{
		std::string key = MaterialKey(albedo);
		return DisplayName(key.empty() ? Utf8(albedo.parent_path().filename()) : key);
	}

	bool CopyMaterial(const MaterialMaps& maps, const std::filesystem::path& setFolder, const std::string& asset, std::string& error)
	{
		if (maps.albedo.empty()) {
			error = "a material needs an albedo map";
			return false;
		}
		const std::filesystem::path target = setFolder / asset;
		if (std::filesystem::exists(target)) {
			error = Utf8(target) + " already exists";
			return false;
		}
		const std::pair<const char*, const std::filesystem::path*> kinds[] = {
			{ "albedo", &maps.albedo }, { "normal", &maps.normal }, { "roughness", &maps.roughness }, { "ao", &maps.ao }, { "height", &maps.height } };
		try {
			std::filesystem::create_directories(target);
			for (const auto& [stem, file] : kinds) {
				if (!file->empty()) {
					Copy(*file, target / (stem + Extension(*file)));
				}
			}
			return true;
		}
		catch (const std::exception& e) {
			error = e.what();
			std::error_code ec;
			std::filesystem::remove_all(target, ec);
			return false;
		}
	}

	bool AverageColor(const std::filesystem::path& image, glm::vec3& color)
	{
		//Read through the file system, so paths outside the ANSI code page work too
		std::ifstream in(image, std::ios::binary);
		if (!in) {
			return false;
		}
		const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
		int width = 0, height = 0, channels = 0;
		unsigned char* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 3);
		if (!pixels) {
			return false;
		}
		const size_t texels = static_cast<size_t>(width) * height;
		glm::dvec3 sum(0.0);
		for (size_t i = 0; i < texels; i++) {
			sum += glm::dvec3(pixels[i * 3], pixels[i * 3 + 1], pixels[i * 3 + 2]);
		}
		stbi_image_free(pixels);
		color = glm::vec3(sum / (255.0 * static_cast<double>(std::max<size_t>(texels, 1))));
		return true;
	}

	std::filesystem::path ModelListFile(const std::filesystem::path& vegetationDir, const std::string& setId)
	{
		return setId == modelsets::defaultId ? vegetationDir / "vegetation_models.user.json" : vegetationDir / "sets" / setId / "set.json";
	}

	std::filesystem::path MaterialListFile(const std::filesystem::path& texturesDir, const std::string& setId)
	{
		return setId == materialsets::defaultId ? texturesDir / "terrain_materials.user.json" : texturesDir / "sets" / setId / "set.json";
	}

	bool AppendModel(const std::filesystem::path& listFile, const modelsets::Entry& entry, std::string& error, bool replace)
	{
		try {
			nlohmann::json json = ReadOrMake(listFile, "models");
			nlohmann::json& list = json["models"];
			const auto existing = FindByName(list, entry.name);
			if (existing != list.end() && !replace) {
				error = "the set already has a model \"" + entry.name + "\"";
				return false;
			}
			nlohmann::json item = { { "name", entry.name }, { "asset", entry.asset }, { "kind", entry.kind }, { "scale", entry.scale } };
			if (!entry.lods.empty()) {
				item["lods"] = entry.lods;
			}
			if (existing != list.end()) {
				*existing = std::move(item);
			}
			else {
				list.push_back(std::move(item));
			}
			return WriteJson(listFile, json, error);
		}
		catch (const std::exception& e) {
			error = Utf8(listFile) + ": " + e.what();
			return false;
		}
	}

	bool AppendMaterial(const std::filesystem::path& listFile, const TerrainMaterial& material, const std::string& cliffName, std::string& error,
		bool replace)
	{
		try {
			nlohmann::json json = ReadOrMake(listFile, "materials");
			nlohmann::json& list = json["materials"];
			const auto existing = FindByName(list, material.name);
			if (existing != list.end() && !replace) {
				error = "the set already has a material \"" + material.name + "\"";
				return false;
			}
			if (existing == list.end() && static_cast<int>(list.size()) >= materialsets::maxMaterials) {
				error = "the set is full (" + std::to_string(materialsets::maxMaterials) + " materials)";
				return false;
			}
			nlohmann::json item = { { "name", material.name }, { "asset", material.asset }, { "tileSize", material.tileSize },
				{ "fallbackColor", Color(material.fallbackColor) }, { "grass", material.grass }, { "grassColor", Color(material.grassColor) } };
			if (!cliffName.empty()) {
				item["cliffMaterial"] = cliffName;
			}
			if (existing != list.end()) {
				*existing = std::move(item);
			}
			else {
				list.push_back(std::move(item));
			}
			return WriteJson(listFile, json, error);
		}
		catch (const std::exception& e) {
			error = Utf8(listFile) + ": " + e.what();
			return false;
		}
	}

	std::vector<ModelRow> ScanModels(const std::filesystem::path& folder)
	{
		std::vector<std::filesystem::path> files;
		for (const std::filesystem::path& file : Files(folder)) {
			if (IsModel(file)) {
				files.push_back(file);
			}
		}
		for (const std::filesystem::path& sub : Subfolders(folder)) {
			for (const std::filesystem::path& file : Files(sub)) {
				if (IsModel(file)) {
					files.push_back(file);
				}
			}
		}
		std::vector<ModelRow> rows;
		for (const std::filesystem::path& file : files) {
			ModelRow row;
			row.file = file;
			row.name = DisplayName(Utf8(file.stem()));
			rows.push_back(std::move(row));
		}
		return rows;
	}

	std::vector<MaterialRow> ScanMaterials(const std::filesystem::path& folder)
	{
		std::vector<std::filesystem::path> folders = { folder };
		const std::vector<std::filesystem::path> subfolders = Subfolders(folder);
		folders.insert(folders.end(), subfolders.begin(), subfolders.end());
		std::vector<MaterialRow> rows;
		for (const std::filesystem::path& f : folders) {
			MaterialRow row;
			row.maps = FindMaps(f);
			if (row.maps.albedo.empty()) {
				continue;
			}
			row.folder = f;
			row.name = DisplayName(Utf8(f.filename()));
			rows.push_back(std::move(row));
		}
		return rows;
	}

	bool WriteModelSet(const std::filesystem::path& vegetationDir, const std::string& id, const std::vector<ModelRow>& rows,
		const std::map<std::string, std::string>& fallback, std::string& error)
	{
		const std::filesystem::path setsDir = vegetationDir / "sets";
		bool made = false;
		try {
			CheckNewSet(setsDir, id);
			const std::vector<const ModelRow*> included = Included(rows);
			const std::filesystem::path models = setsDir / id / "models";
			std::filesystem::create_directories(models);
			made = true;
			nlohmann::json list = nlohmann::json::array();
			for (const ModelRow* row : included) {
				if (!(row->scale > 0.0f) || !std::isfinite(row->scale)) {
					throw std::runtime_error(row->name + " needs a scale above 0");
				}
				const std::string asset = AssetName(Utf8(row->file.stem()), models);
				if (!CopyModel(row->file, models, asset, error)) {
					throw std::runtime_error(error);
				}
				list.push_back({ { "name", row->name }, { "asset", asset }, { "kind", row->kind }, { "scale", row->scale } });
			}
			const nlohmann::json json = { { "lodTriangles", defaultLodTriangles }, { "fallback", fallback }, { "models", list } };
			if (!WriteJson(setsDir / id / "set.json", json, error)) {
				throw std::runtime_error(error);
			}
			return true;
		}
		catch (const std::exception& e) {
			error = e.what();
			if (made) {
				std::error_code ec;
				std::filesystem::remove_all(setsDir / id, ec);
			}
			return false;
		}
	}

	bool WriteMaterialSet(const std::filesystem::path& texturesDir, const std::string& id, const std::vector<MaterialRow>& rows,
		const std::string& fallbackName, int resolution, std::string& error)
	{
		const std::filesystem::path setsDir = texturesDir / "sets";
		bool made = false;
		try {
			CheckNewSet(setsDir, id);
			const std::vector<const MaterialRow*> included = Included(rows);
			if (static_cast<int>(included.size()) > materialsets::maxMaterials) {
				throw std::runtime_error("a set holds at most " + std::to_string(materialsets::maxMaterials) + " materials");
			}
			if (resolution != 0 && (resolution < materialsets::minResolution || resolution > materialsets::maxResolution)) {
				throw std::runtime_error("resolution must be 0 or from " + std::to_string(materialsets::minResolution) + " to "
					+ std::to_string(materialsets::maxResolution));
			}
			const std::filesystem::path folder = setsDir / id;
			std::filesystem::create_directories(folder);
			made = true;
			nlohmann::json list = nlohmann::json::array();
			for (const MaterialRow* row : included) {
				if (!(row->tileSize > 0.0f) || !std::isfinite(row->tileSize)) {
					throw std::runtime_error(row->name + " needs a tile size above 0");
				}
				const std::string asset = AssetName(Utf8(row->folder.filename()), folder);
				if (!CopyMaterial(row->maps, folder, asset, error)) {
					throw std::runtime_error(error);
				}
				glm::vec3 color(0.5f);
				AverageColor(row->maps.albedo, color);
				list.push_back({ { "name", row->name }, { "asset", asset }, { "tileSize", row->tileSize }, { "fallbackColor", Color(color) },
					{ "grass", 0.0f }, { "grassColor", Color(color) } });
			}
			nlohmann::json json = { { "fallback", fallbackName }, { "materials", list } };
			if (resolution > 0) {
				json["resolution"] = resolution;
			}
			if (!WriteJson(folder / "set.json", json, error)) {
				throw std::runtime_error(error);
			}
			return true;
		}
		catch (const std::exception& e) {
			error = e.what();
			if (made) {
				std::error_code ec;
				std::filesystem::remove_all(setsDir / id, ec);
			}
			return false;
		}
	}
}
