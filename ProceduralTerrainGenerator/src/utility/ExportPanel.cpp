#include "ExportPanel.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <new>
#include <system_error>

#include "imgui.h"

#include "FileIO.h"
#include "Preset.h"
#include "TextureClass.h"

ExportPanel::MaterialSource ExportPanel::SplatSource(const TextureClass& splat, std::vector<std::string> names)
{
	MaterialSource source;
	source.names = std::move(names);
	const int count = static_cast<int>(source.names.size());
	source.read = [texture = &splat, count] {
		const int width = texture->GetWidth(), height = texture->GetHeight(), layers = texture->GetLayers();
		std::vector<uint8_t> bytes(static_cast<size_t>(width) * height * layers * 4);
		texture->Read(GL_RGBA, GL_UNSIGNED_BYTE, static_cast<int>(bytes.size()), bytes.data());
		return splatmap::FromLayers(bytes.data(), width, height, layers, std::min(count, 4 * layers));
	};
	return source;
}

ExportPanel::BiomeSource ExportPanel::BiomeTableSource(const std::vector<biome::Biome>& table, std::function<BiomeMap()> readIds, const TextureClass& colors)
{
	BiomeSource source;
	for (size_t b = 0; b < table.size(); b++) {
		exportpack::Biome out;
		out.id = static_cast<int>(b);
		out.name = table[b].name;
		out.color[0] = table[b].color.r;
		out.color[1] = table[b].color.g;
		out.color[2] = table[b].color.b;
		source.table.push_back(out);
	}
	source.readIds = std::move(readIds);
	source.readColors = [texture = &colors] {
		std::vector<float> rgba(static_cast<size_t>(texture->GetWidth()) * texture->GetHeight() * 4);
		texture->Read(GL_RGBA, GL_FLOAT, static_cast<int>(rgba.size() * sizeof(float)), rgba.data());
		return rgba;
	};
	return source;
}

ExportPanel::ExportPanel(std::filesystem::path _folder) : folder(std::move(_folder))
{
}

std::string ExportPanel::HeightFileName(const Target& target) const
{
	return heightmap::FileName(std::string(name) + "_height" + target.suffix, format, target.width, target.height);
}

void ExportPanel::SetError(const std::string& fileName, const std::string& error, const std::string& saved)
{
	status = "Error (" + fileName + "): " + error;
	if (!saved.empty()) {
		status += "\nSaved before the error: " + saved;
	}
	statusIsError = true;
}

namespace {
	bool WritePng(const std::filesystem::path& packFolder, const exportpack::File& file, const std::vector<uint8_t>& pixels, int width, int height,
		int channels, exportpack::Manifest& manifest, std::string& saved, std::string& errorFile, std::string& error)
	{
		if (!splatmap::WritePng8(packFolder / file.path, pixels, width, height, channels, error)) {
			errorFile = file.path;
			return false;
		}
		manifest.files.push_back(file);
		saved += (saved.empty() ? "" : ", ") + file.path;
		return true;
	}

	bool WriteMaterials(const std::string& packName, std::vector<std::string>& names, splatmap::Shares& shares,
		const std::filesystem::path& packFolder, exportpack::Manifest& manifest, std::string& saved, std::string& errorFile, std::string& error,
		const std::atomic<bool>* cancel)
	{
		splatmap::Normalize(shares);
		const std::vector<float> coverage = splatmap::Coverage(shares);
		const int count = shares.channels;

		//Unity alphamaps: 4 materials per RGBA file
		for (int first = 0; first < count; first += 4) {
			if (IsCancelled(cancel)) {
				return false;
			}
			const std::string file = packName + "_splat_" + std::to_string(first / 4) + ".png";
			if (!WritePng(packFolder, exportpack::Png8File(file, "splat", 4), splatmap::Rgba(shares, first), shares.width, shares.height, 4,
				manifest, saved, errorFile, error)) {
				return false;
			}
		}
		//A weight map for every material that is on the map
		for (int m = 0; m < count; m++) {
			if (IsCancelled(cancel)) {
				return false;
			}
			exportpack::Material material;
			material.id = m;
			material.name = m < static_cast<int>(names.size()) ? names[m] : "material " + std::to_string(m);
			material.splatFile = packName + "_splat_" + std::to_string(m / 4) + ".png";
			material.splatChannel = m % 4;
			material.coverage = coverage[m];
			if (coverage[m] > 0.0f) {
				char id[8];
				std::snprintf(id, sizeof(id), "%02d", m);
				material.weightFile = packName + "_weight_" + id + "_" + splatmap::SafeName(material.name) + ".png";
				if (!WritePng(packFolder, exportpack::Png8File(material.weightFile, "weight", 1), splatmap::Channel(shares, m),
					shares.width, shares.height, 1, manifest, saved, errorFile, error)) {
					return false;
				}
			}
			manifest.materials.push_back(material);
		}
		return true;
	}

	bool WriteBiomes(const std::string& packName, const std::vector<exportpack::Biome>& table, const BiomeMap& ids,
		const std::vector<float>& colors, const std::filesystem::path& packFolder, exportpack::Manifest& manifest, std::string& saved,
		std::string& errorFile, std::string& error, const std::atomic<bool>* cancel)
	{
		const int width = ids.GetWidth(), height = ids.GetHeight();
		if (!WritePng(packFolder, exportpack::Png8File(packName + "_biome_ids.png", "biome_ids", 1), splatmap::BiomeIds(ids), width, height, 1,
			manifest, saved, errorFile, error)) {
			return false;
		}
		if (IsCancelled(cancel)) {
			return false;
		}
		if (colors.size() == ids.Size() * 4 && !WritePng(packFolder, exportpack::Png8File(packName + "_biome_colors.png", "biome_colors", 3),
			splatmap::Colors(colors.data(), ids.Size()), width, height, 3, manifest, saved, errorFile, error)) {
			return false;
		}
		const std::vector<float> coverage = splatmap::BiomeCoverage(ids, static_cast<int>(table.size()));
		for (size_t b = 0; b < table.size(); b++) {
			exportpack::Biome biome = table[b];
			biome.coverage = coverage[b];
			manifest.biomes.push_back(biome);
		}
		return true;
	}
}

void ExportPanel::ExportAll(const Pack& pack)
{
	struct HeightTask {
		std::string suffix;
		std::string fileName;
		HeightField map;
	};
	struct MaterialsTask {
		std::vector<std::string> names;
		splatmap::Shares shares;
		std::optional<std::vector<engineexport::MaterialTextures>> textures;
	};
	struct BiomesTask {
		std::vector<exportpack::Biome> table;
		BiomeMap ids;
		std::vector<float> colors;
	};
	struct PlantsTask {
		vegexport::Input input;
		std::vector<glm::vec4> surface;
		BiomeMap ids;
	};
	struct ExportTask {
		std::filesystem::path packFolder;
		std::string packName;
		heightmap::Format format = heightmap::Format::PNG16;
		heightmap::ValueRange range{};
		float metresPerUnit = 1.0f;
		exportpack::Manifest manifest;
		std::vector<HeightTask> heightmaps;
		std::optional<std::string> extraR16File;
		std::optional<MaterialsTask> materials;
		std::optional<std::string> engineScriptsFolder;
		std::optional<BiomesTask> biomes;
		std::optional<meshexport::Settings> meshSettings;
		std::optional<PlantsTask> plants;
		bool exportModels = false;
	};

	const std::filesystem::path packFolder = PackFolder();
	try {
		ExportTask task;
		task.packFolder = packFolder;
		task.packName = name;
		task.format = format;
		task.range = pack.range;
		task.metresPerUnit = pack.metresPerUnit;
		task.manifest.name = name;
		task.manifest.mode = pack.mode;
		task.manifest.range = pack.range;
		task.manifest.metresPerUnit = pack.metresPerUnit;
		task.manifest.metresPerTexel = pack.metresPerTexel;
		task.manifest.seaLevel = pack.seaLevel;
		task.manifest.worldOrigin = pack.worldOrigin;
		if (pack.generation) {
			task.manifest.generation = pack.generation();
		}

		for (const Target& target : pack.heightmaps) {
			task.heightmaps.push_back({ target.suffix, HeightFileName(target), target.read() });
		}
		if (exportScripts && format != heightmap::Format::R16 && !pack.heightmaps.empty()) {
			const Target& target = pack.heightmaps[0];
			task.extraR16File = heightmap::FileName(std::string(name) + "_height" + target.suffix, heightmap::Format::R16, target.width,
				target.height);
		}
		if (exportMaterials && pack.materials) {
			MaterialsTask m;
			m.names = pack.materials->names;
			m.shares = pack.materials->read();
			if (exportTextures && pack.materials->textures) {
				m.textures = pack.materials->textures(pack.metresPerTexel);
			}
			task.materials = std::move(m);
		}
		if (exportScripts) {
			task.engineScriptsFolder = engineScriptsFolder;
		}
		if (exportBiomes && pack.biomes) {
			task.biomes = BiomesTask{ pack.biomes->table, pack.biomes->readIds(), pack.biomes->readColors() };
		}
		if (meshFormat != 0) {
			meshexport::Settings& settings = task.meshSettings.emplace();
			settings.name = name;
			settings.format = static_cast<meshexport::Format>(meshFormat - 1);
			settings.lodLevels = lodLevels;
			settings.tileMetres = tileTexels[tileChoice] * pack.metresPerTexel;
			settings.metresPerUnit = pack.metresPerUnit;
			settings.metresPerTexel = pack.metresPerTexel;
			settings.water = exportWater;
			if (exportWater) {
				settings.seaLevel = pack.seaLevel;
				if (pack.riverWater) {
					settings.riverWater = pack.riverWater();
				}
			}
			task.manifest.tileMetres = std::max(settings.tileMetres, 0.0f);
		}
		if (exportVegetation && pack.vegetation) {
			task.plants = PlantsTask{ pack.vegetation->input(), pack.vegetation->readSurface(), pack.vegetation->readIds() };
			task.plants->input.metresPerUnit = pack.metresPerUnit;
		}
		task.exportModels = exportModels;

		pending = Pending{ packFolder, exportpack::Manifest(), std::string(), 0, format };
		job.Start([task = std::move(task)](const auto& cancel) mutable -> Background {
			Background result;
			result.manifest = std::move(task.manifest);
			result.format = task.format;
			try {
				if (IsCancelled(cancel.get())) {
					result.cancelled = true;
					return result;
				}
				for (size_t i = 0; i < task.heightmaps.size(); i++) {
					if (IsCancelled(cancel.get())) {
						result.cancelled = true;
						return result;
					}
					const HeightTask& ht = task.heightmaps[i];
					if (i == 0) {
						result.manifest.width = ht.map.GetWidth();
						result.manifest.height = ht.map.GetHeight();
						result.manifest.mapValues = heightmap::MinMax(ht.map);
					}
					size_t mapClipped = 0;
					if (!heightmap::Export(task.packFolder / ht.fileName, ht.map, task.format, task.range, mapClipped, result.error,
						task.metresPerUnit)) {
						result.errorFile = ht.fileName;
						return result;
					}
					result.manifest.files.push_back(exportpack::HeightFile(ht.fileName, std::string("height") + ht.suffix, task.format));
					result.saved += (result.saved.empty() ? "" : ", ") + ht.fileName;
					result.clipped += mapClipped;
				}
				if (task.extraR16File && !task.heightmaps.empty()) {
					if (IsCancelled(cancel.get())) {
						result.cancelled = true;
						return result;
					}
					size_t mapClipped = 0;
					if (!heightmap::Export(task.packFolder / *task.extraR16File, task.heightmaps[0].map, heightmap::Format::R16, task.range,
						mapClipped, result.error, task.metresPerUnit)) {
						result.errorFile = *task.extraR16File;
						return result;
					}
					result.manifest.files.push_back(exportpack::HeightFile(*task.extraR16File, "height", heightmap::Format::R16));
					result.saved += ", " + *task.extraR16File;
				}
				if (task.materials) {
					if (!WriteMaterials(task.packName, task.materials->names, task.materials->shares, task.packFolder, result.manifest,
						result.saved, result.errorFile, result.error, cancel.get())) {
						if (IsCancelled(cancel.get())) {
							result.cancelled = true;
						}
						return result;
					}
					if (task.materials->textures) {
						if (IsCancelled(cancel.get())) {
							result.cancelled = true;
							return result;
						}
						if (!engineexport::CopyMaterialTextures(*task.materials->textures, result.manifest.materials, task.packFolder,
							result.manifest.files, result.error)) {
							result.errorFile = "material textures";
							return result;
						}
						result.saved += ", material textures";
					}
				}
				if (task.engineScriptsFolder) {
					if (IsCancelled(cancel.get())) {
						result.cancelled = true;
						return result;
					}
					if (!engineexport::CopyEngineScripts(*task.engineScriptsFolder, task.packFolder, result.manifest.files, result.error)) {
						result.errorFile = "engine scripts";
						return result;
					}
					result.saved += ", engine/";
				}
				if (task.biomes) {
					if (!WriteBiomes(task.packName, task.biomes->table, task.biomes->ids, task.biomes->colors, task.packFolder, result.manifest,
						result.saved, result.errorFile, result.error, cancel.get())) {
						if (IsCancelled(cancel.get())) {
							result.cancelled = true;
						}
						return result;
					}
				}
				if (task.meshSettings && !task.heightmaps.empty()) {
					if (IsCancelled(cancel.get())) {
						result.cancelled = true;
						return result;
					}
					for (const exportpack::File& file : result.manifest.files) {
						if (file.content == "biome_colors") {
							task.meshSettings->terrainTexture = file.path;
						}
					}
					result.meshes = meshexport::Write(task.heightmaps[0].map, *task.meshSettings, task.packFolder);
				}
				if (task.plants && !task.heightmaps.empty()) {
					if (IsCancelled(cancel.get())) {
						result.cancelled = true;
						return result;
					}
					result.vegetation = vegexport::Write(task.heightmaps[0].map, task.plants->surface, task.plants->ids, task.plants->input,
						task.packName, task.exportModels, task.packFolder);
				}
				if (IsCancelled(cancel.get())) {
					result.cancelled = true;
				}
			}
			catch (const std::bad_alloc&) {
				result.meshes.reset();
				result.vegetation.reset();
				result.errorFile = "export";
				result.error = "not enough memory";
			}
			catch (const std::exception& e) {
				result.meshes.reset();
				result.vegetation.reset();
				result.errorFile = "export";
				result.error = e.what();
			}
			return result;
		});
		status = std::string("Exporting to ") + name + "/...";
		statusIsError = false;
	}
	catch (const std::exception& e) {
		SetError("export", e.what(), "");
		pending.reset();
	}
}

void ExportPanel::PollBackground()
{
	std::optional<Background> result = job.TryTake();
	if (!result || !pending) {
		return;
	}
	if (result->cancelled) {
		status = "Export cancelled.";
		statusIsError = false;
		existsCacheDirty = true;
		pending.reset();
		return;
	}
	if (!result->error.empty()) {
		SetError(result->errorFile.empty() ? "export" : result->errorFile, result->error, result->saved);
		existsCacheDirty = true;
		pending.reset();
		return;
	}
	pending->manifest = std::move(result->manifest);
	pending->saved = std::move(result->saved);
	pending->clipped = result->clipped;
	pending->format = result->format;

	exportpack::Manifest& manifest = pending->manifest;
	auto addFiles = [&](const std::vector<exportpack::File>& files) {
		for (const exportpack::File& file : files) {
			manifest.files.push_back(file);
			pending->saved += (pending->saved.empty() ? "" : ", ") + file.path;
		}
	};
	std::string times;
	char line[160];
	if (result->meshes) {
		const meshexport::Result& meshes = *result->meshes;
		if (!meshes.ok) {
			SetError("meshes", meshes.error, pending->saved);
			existsCacheDirty = true;
			pending.reset();
			return;
		}
		addFiles(meshes.files);
		manifest.meshLevels = meshes.levels;
		manifest.waterMesh = meshes.waterFile;
		manifest.waterNodes = meshes.waterNodes;
		std::snprintf(line, sizeof(line), "\nMeshes built in %.1f s", meshes.ms / 1000.0);
		times += line;
	}
	if (result->vegetation) {
		const vegexport::Result& vegetation = *result->vegetation;
		if (!vegetation.ok) {
			SetError("vegetation", vegetation.error, pending->saved);
			existsCacheDirty = true;
			pending.reset();
			return;
		}
		addFiles(vegetation.files);
		manifest.vegetationInstances = vegetation.instances;
		for (const exportpack::File& file : vegetation.files) {
			if (file.content == "vegetation") {
				manifest.vegetationFile = file.path;
			}
			else {
				manifest.vegetationModels.push_back(file.path);
			}
		}
		std::snprintf(line, sizeof(line), "\nVegetation: %zu plants, %zu model files in %.1f s", vegetation.instances, manifest.vegetationModels.size(),
			vegetation.ms / 1000.0);
		times += line;
		if (vegetation.kept == vegexport::Kept::TREES_ONLY) {
			times += " (over the limit: trees only)";
		}
		else if (vegetation.kept == vegexport::Kept::NONE) {
			times += " (over the limit: none)";
		}
		for (const std::string& error : vegetation.modelErrors) {
			times += "\nModel not written: " + error;
		}
	}
	Finish();
	status += times;
}

void ExportPanel::Finish()
{
	Pending& p = *pending;
	const std::string manifestName = exportpack::ManifestName(p.manifest.name);
	const std::string json = exportpack::ToJson(p.manifest);
	std::string error;
	if (!WriteFileAtomic(p.folder / manifestName, json.data(), json.size(), error)) {
		SetError(manifestName, error, p.saved);
		existsCacheDirty = true;
		pending.reset();
		return;
	}
	p.saved += ", " + manifestName;

	std::error_code ec;
	std::u8string location = std::filesystem::absolute(p.folder, ec).u8string();
	status = "Saved: " + p.saved + "\nFolder: " + std::string(location.begin(), location.end());
	if (p.clipped > 0) {
		status += p.format == heightmap::Format::EXR32 ? "\nInvalid (non-finite) cells replaced: " : "\nCells outside the value range were clipped: ";
		status += std::to_string(p.clipped);
	}
	statusIsError = false;
	existsCacheDirty = true;
	pending.reset();
}

void ExportPanel::ImGuiDraw(const Pack& pack)
{
	PollBackground();
	const bool busy = job.IsRunning();
	ImGui::BeginDisabled(busy);

	int selectedFormat = static_cast<int>(format);
	if (ImGui::Combo("Height format", &selectedFormat, "PNG 16-bit\0RAW 16-bit (R16)\0EXR 32-bit float (metres)\0")) {
		format = static_cast<heightmap::Format>(selectedFormat);
	}
	ImGui::SetItemTooltip("PNG / R16: Unreal and Unity landscapes (16-bit, fixed value range).\n"
		"EXR: exact heights in metres, e.g. for Godot, Blender or Houdini.");

	if (pack.materials || pack.biomes) {
		ImGui::BeginDisabled(!pack.materials);
		ImGui::Checkbox("Material maps", &exportMaterials);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Shares of the surface materials, 8-bit PNG:\n"
			"_splat_N: 4 materials per RGBA file (Unity alphamaps)\n"
			"_weight_ID_name: one greyscale map per material on the map (Unreal layers, Godot)");
		ImGui::BeginDisabled(!pack.materials || !exportMaterials || !pack.materials->textures);
		ImGui::Checkbox("Material textures", &exportTextures);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("materials/<asset>/: albedo, normal (OpenGL) and roughness of every material on the map,\n"
			"for the engine importers (materials without downloaded textures get their color)");
		ImGui::BeginDisabled(!pack.biomes);
		ImGui::Checkbox("Biome maps", &exportBiomes);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("_biome_ids: biome id per texel (8-bit greyscale), names in the .json\n_biome_colors: the biome colors of the app (RGB)");
	}
	else if (pack.layersMissing) {
		ImGui::TextDisabled("%s", pack.layersMissing);
	}

	ImGui::Combo("Terrain mesh", &meshFormat, "None\0glTF binary (.glb)\0OBJ\0");
	ImGui::SetItemTooltip("Terrain as triangles in metres (Y up): one file per level of detail, tiles as separate objects.\n"
		"glTF: one compact file, colored with the biome colors when biome maps are exported.\nOBJ: plain text, large files.");
	if (meshFormat != 0) {
		ImGui::SliderInt("Levels of detail", &lodLevels, 1, 5);
		ImGui::SetItemTooltip("LOD 0 = every texel; each next level has about 4 times fewer triangles (simplified where the terrain is flat).\n"
			"The largest height error of every level is in the .json.");
		//Texels, so a map with large pixels (an imported DEM) is not cut into thousands of tiny tiles
		std::string tileNames;
		for (float texels : tileTexels) {
			char item[64];
			if (texels > 0.0f) {
				std::snprintf(item, sizeof(item), "%.0f texels (%.0f m)", texels, texels * pack.metresPerTexel);
			}
			else {
				std::snprintf(item, sizeof(item), "Whole map");
			}
			tileNames += item;
			tileNames += '\0';
		}
		ImGui::Combo("Tile size", &tileChoice, tileNames.c_str());
		const bool anyWater = pack.seaLevel.has_value() || static_cast<bool>(pack.riverWater);
		ImGui::BeginDisabled(!anyWater);
		ImGui::Checkbox("Water", &exportWater);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip(anyWater ? "_water file: the sea surface over the map, rivers and lakes (Region method)" : "This map has no sea, rivers or lakes");
		if (pack.riverWaterMissing) {
			ImGui::TextDisabled("%s", pack.riverWaterMissing);
		}
	}

	ImGui::BeginDisabled(!pack.vegetation);
	bool vegetationChecked = exportVegetation && pack.vegetation;
	if (ImGui::Checkbox("Vegetation", &vegetationChecked)) {
		exportVegetation = vegetationChecked;
	}
	ImGui::EndDisabled();
	if (pack.vegetation) {
		ImGui::SetItemTooltip("_vegetation.json: every tree, shrub and rock of the map as the infinite world places them\n"
			"(position in metres, yaw, scale, model and variant), with the list of models");
		if (exportVegetation) {
			ImGui::Checkbox("Vegetation models", &exportModels);
			ImGui::SetItemTooltip("vegetation/<model>.glb for every model on the map, one node per variant, with its textures");
		}
	}
	else {
		ImGui::SetItemTooltip("%s", pack.vegetationMissing ? pack.vegetationMissing : "No vegetation in this mode");
	}

	ImGui::Checkbox("Engine import scripts", &exportScripts);
	ImGui::SetItemTooltip("engine/: importers that build the terrain from this pack, with an R16 copy of the height map they read\n"
		"engine/unity: Unity Terrain, layers, trees and water (models need the glTFast package)\n"
		"engine/godot: Godot 4 editor plugin (needs Terrain mesh = glTF)\nengine/README.md: how to run them");
	if (exportScripts && meshFormat != 1) {
		ImGui::TextDisabled("Godot needs Terrain mesh = glTF");
	}

	ImGui::InputText("Pack name", name, sizeof(name));

	const bool validName = preset::IsValidName(name);
	bool exists = false;
	std::string files;
	if (validName) {
		std::string key = std::string(name) + "|" + std::to_string(static_cast<int>(format));
		const std::filesystem::path packFolder = PackFolder();
		for (const Target& target : pack.heightmaps) {
			const std::string fileName = HeightFileName(target);
			key += "|" + fileName;
			files += (files.empty() ? "" : ", ") + fileName;
		}
		if (exportMaterials && pack.materials) {
			files += ", material maps";
			if (exportTextures && pack.materials->textures) {
				files += ", material textures";
			}
		}
		if (exportBiomes && pack.biomes) {
			files += ", biome maps";
		}
		if (meshFormat != 0) {
			files += ", " + std::to_string(lodLevels) + " terrain mesh file" + (lodLevels > 1 ? "s" : "");
		}
		if (exportVegetation && pack.vegetation) {
			files += std::string(", ") + name + "_vegetation.json" + (exportModels ? " and its models" : "");
		}
		if (exportScripts) {
			files += ", engine scripts";
		}
		const std::string manifestName = exportpack::ManifestName(name);
		files += ", " + manifestName;
		const double now = ImGui::GetTime();
		if (existsCacheDirty || cachedExistsKey != key || now - lastExistsCheckTime >= 2.0 || now < lastExistsCheckTime) {
			std::error_code ec;
			bool found = std::filesystem::exists(packFolder / manifestName, ec);
			for (const Target& target : pack.heightmaps) {
				found |= std::filesystem::exists(packFolder / HeightFileName(target), ec);
			}
			cachedExists = found;
			cachedExistsKey = std::move(key);
			existsCacheDirty = false;
			lastExistsCheckTime = now;
		}
		exists = cachedExists;
	}

	ImGui::BeginDisabled(!validName || pack.heightmaps.empty());
	if (ImGui::Button(exists ? "Overwrite export" : "Export")) {
		ExportAll(pack);
	}
	ImGui::EndDisabled();
	//The whole section stays disabled while exporting; Cancel remains active outside BeginDisabled(busy)
	ImGui::EndDisabled();
	if (busy) {
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			job.Cancel();
			status = "Cancelling export...";
			statusIsError = false;
		}
	}

	if (name[0] != '\0' && !validName) {
		ImGui::TextWrapped("Use letters, digits, spaces, '-' and '_' only.");
	}
	else if (validName) {
		const std::string location = (std::filesystem::path(folder) / name).generic_string();
		ImGui::TextWrapped(exists ? "Replaces in %s/: %s" : "Writes to %s/: %s", location.c_str(), files.c_str());
	}

	if (!status.empty()) {
		ImGui::PushStyleColor(ImGuiCol_Text, statusIsError ? ImVec4(1.0f, 0.3f, 0.3f, 1.0f) : ImVec4(0.4f, 1.0f, 0.4f, 1.0f));
		ImGui::TextWrapped("%s", status.c_str());
		ImGui::PopStyleColor();
	}
}
