#include "AssetImportPanel.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <system_error>
#include <vector>

#include "imgui.h"

#include "FileDialog.h"
#include "MaterialSets.h"
#include "ModelSets.h"
#include "PathUtf8.h"
#include "TerrainMaterials.h"
#include "VegetationModels.h"
#include "utilities.h"

namespace
{
	//Kinds of models; the kind picks the placement layer (vegetation::LayerOfKind)
	const char* const kinds[] = { "tree", "shrub", "rock" };
	constexpr int kindCount = static_cast<int>(sizeof(kinds) / sizeof(kinds[0]));

	const wchar_t* const modelFilter = L"glTF model (*.gltf, *.glb)\0*.gltf;*.glb\0";
	const wchar_t* const imageFilter = L"Image (*.jpg, *.jpeg, *.png)\0*.jpg;*.jpeg;*.png\0";

	void Message(const std::string& text, bool failed)
	{
		if (text.empty()) {
			return;
		}
		ImGui::PushStyleColor(ImGuiCol_Text, failed ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(0.5f, 0.9f, 0.5f, 1.0f));
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

	//Why a form cannot be sent, shown under its button; empty = it can
	void Reason(const std::string& reason)
	{
		if (!reason.empty()) {
			ImGui::TextDisabled("%s", reason.c_str());
		}
	}

	//Layer sizes offered for a new texture set; 0 = the size of its first material
	const int resolutions[] = { 0, 512, 1024, 2048 };
	const char* const resolutionNames[] = { "Auto (first material)", "512", "1024", "2048" };

	//Why a new set cannot be created with that id; empty = it can
	std::string SetIdProblem(const std::string& id, const std::vector<std::string>& existing)
	{
		if (id.empty() || id != assetimport::SetId(id)) {
			return "The set id must be lowercase letters, digits and _";
		}
		if (std::find(existing.begin(), existing.end(), id) != existing.end()) {
			return "A set \"" + id + "\" already exists";
		}
		return {};
	}

	//Why the included rows of a new set cannot be written; empty = they can
	template<typename Row>
	std::string RowsProblem(const std::vector<Row>& rows)
	{
		std::vector<std::string> names;
		for (const Row& row : rows) {
			if (!row.include) {
				continue;
			}
			if (row.name.empty()) {
				return "Every included row needs a name";
			}
			if (std::find(names.begin(), names.end(), row.name) != names.end()) {
				return "The name \"" + row.name + "\" is used twice";
			}
			names.push_back(row.name);
		}
		return names.empty() ? "Include at least one row" : std::string();
	}

	bool ContainsIgnoreCase(const std::string& haystack, const std::string& needle)
	{
		if (needle.empty()) {
			return true;
		}
		const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
			return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
		});
		return it != haystack.end();
	}

	//File dialog starting in the folder of the last choice; a failure is reported in message
	std::optional<std::filesystem::path> ChooseFile(const wchar_t* filter, std::filesystem::path& lastFolder, std::string& message, bool& failed)
	{
		std::string error;
		std::optional<std::filesystem::path> file = OpenFileDialog(filter, lastFolder, error);
		if (file) {
			lastFolder = file->parent_path();
		}
		else if (!error.empty()) {
			message = error;
			failed = true;
		}
		return file;
	}
}

void AssetImportPanel::Update(VegetationModels& models, TerrainMaterials& materials)
{
	std::optional<Result> result = job.TryTake();
	if (!result) {
		return;
	}
	const bool model = result->target == Result::Target::MODEL || result->target == Result::Target::MODEL_SET;
	std::string& message = model ? modelMessage : materialMessage;
	bool& failed = model ? modelFailed : materialFailed;
	failed = !result->ok;
	if (!result->ok) {
		message = result->error;
		return;
	}
	std::string error;
	//A new set: switched to and kept for the next start
	if (result->target == Result::Target::MODEL_SET || result->target == Result::Target::MATERIAL_SET) {
		if (!(model ? models.SwitchSet(result->setId, error) : materials.SwitchSet(result->setId, error))) {
			message = "Created, but the set cannot be read: " + error;
			failed = true;
			return;
		}
		modelsets::Settings settings = modelsets::ReadSettings(modelsets::settingsFile);
		(model ? settings.modelSet : settings.textureSet) = result->setId;
		message = "Created the set " + result->setId;
		if (!modelsets::WriteSettings(modelsets::settingsFile, settings, error)) {
			message += ", but it is not kept for the next start: " + error;
		}
		return;
	}
	//The set may have been switched while copying: the new entry is in the set it was added to, which is read when chosen again
	const bool active = result->setId == (model ? models.ActiveSet() : materials.ActiveSet());
	if (active && !(model ? models.ReloadSet(error) : materials.ReloadSet(error))) {
		message = "Copied, but the set cannot be read: " + error;
		failed = true;
		return;
	}
	if (active) {
		if (model) {
			models.SelectPreview(result->name);
		}
		else {
			materials.SelectPreview(result->name);
		}
	}
	message = "Added \"" + result->name + "\" to the set " + result->setId;
}

void AssetImportPanel::ModelsImGui(VegetationModels& models)
{
	if (!ImGui::CollapsingHeader("Add models")) {
		return;
	}
	const bool busy = job.IsRunning();
	ImGui::BeginDisabled(busy);
	if (ImGui::Button("Add model...")) {
		if (std::optional<std::filesystem::path> file = ChooseFile(modelFilter, lastFolder, modelMessage, modelFailed)) {
			modelForm = ModelForm{};
			modelForm.open = true;
			modelForm.file = *file;
			modelForm.name = assetimport::DisplayName(platform::StemUtf8(*file));
			modelMessage.clear();
		}
	}
	ImGui::SetItemTooltip("Copies a glTF model (with its .bin and textures) or a GLB file into the active set");
	ImGui::SameLine();
	if (ImGui::Button("New set from folder...##models")) {
		std::string error;
		if (std::optional<std::filesystem::path> folder = OpenFolderDialog(lastFolder, error)) {
			lastFolder = *folder;
			modelMessage.clear();
			modelSetForm = ModelSetForm{};
			modelSetForm.rows = assetimport::ScanModels(*folder);
			if (modelSetForm.rows.empty()) {
				modelMessage = "No .gltf or .glb files in " + platform::ToUtf8(*folder) + " or its subfolders";
				modelFailed = true;
			}
			else {
				modelSetForm.open = true;
				modelSetForm.folder = *folder;
				modelSetForm.id = assetimport::SetId(platform::FileNameUtf8(*folder));
				modelSetForm.existingIds = models.SetIds();
			}
		}
		else if (!error.empty()) {
			modelMessage = error;
			modelFailed = true;
		}
	}
	ImGui::SetItemTooltip("A new model set from the glTF / GLB files of a folder and its subfolders");
	ImGui::EndDisabled();
	if (busy) {
		ImGui::SameLine();
		ImGui::TextDisabled("Copying...");
	}
	if (modelForm.open) {
		ModelFormImGui(models);
	}
	if (modelSetForm.open) {
		ModelSetImGui(models);
	}
	Message(modelMessage, modelFailed);
}

void AssetImportPanel::ModelFormImGui(VegetationModels& models)
{
	ImGui::SeparatorText(platform::FileNameUtf8(modelForm.file).c_str());
	ImGui::PushID("modelForm");
	utilities::InputString("Name", modelForm.name);
	ImGui::SetItemTooltip("Biomes name their plants by this name");
	ImGui::Combo("Kind", &modelForm.kind, kinds, kindCount);
	ImGui::SetItemTooltip("Trees: sparse cells, seen from far; shrubs and rocks: dense cells, only near");
	ImGui::SliderFloat("Scale", &modelForm.scale, 0.01f, 100.0f, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Multiplies the model as loaded (glTF is in metres; 1 m = 4 world units)");

	const std::string setId = models.ActiveSet();
	const bool isDefault = setId == modelsets::defaultId;
	const std::vector<VegetationModels::Model>& list = models.GetModels();
	const bool listed = std::any_of(list.begin(), list.end(), [&](const VegetationModels::Model& m) { return m.name == modelForm.name; });
	std::string reason;
	if (modelForm.name.empty()) {
		reason = "Give the model a name";
	}
	else if (listed && !isDefault) {
		reason = "The set already has a model of that name";
	}
	ImGui::TextDisabled("Into the set %s%s", setId.c_str(), isDefault ? " (res/vegetation/vegetation_models.user.json)" : "");
	if (listed && isDefault) {
		ImGui::TextDisabled("Replaces the model \"%s\" of the default set", modelForm.name.c_str());
	}

	ImGui::BeginDisabled(!reason.empty() || job.IsRunning());
	if (ImGui::Button("Add")) {
		modelsets::Set set;
		std::string error;
		if (!modelsets::ReadSet(models.ResourceDir(), setId, set, error)) {
			modelMessage = error;
			modelFailed = true;
		}
		else {
			const std::filesystem::path source = modelForm.file, modelsFolder = set.folder / "models";
			const std::filesystem::path listFile = assetimport::ModelListFile(models.ResourceDir(), setId);
			modelsets::Entry entry;
			entry.name = modelForm.name;
			entry.kind = kinds[modelForm.kind];
			entry.scale = modelForm.scale;
			job.Start([source, modelsFolder, listFile, entry, setId, isDefault]() mutable {
				Result result;
				result.target = Result::Target::MODEL;
				result.name = entry.name;
				result.setId = setId;
				entry.asset = assetimport::AssetName(platform::StemUtf8(source), modelsFolder);
				if (!assetimport::CopyModel(source, modelsFolder, entry.asset, result.error)) {
					return result;
				}
				if (!assetimport::AppendModel(listFile, entry, result.error, isDefault)) {
					std::error_code ec;
					std::filesystem::remove_all(modelsFolder / entry.asset, ec);
					return result;
				}
				result.ok = true;
				return result;
			});
			modelForm.open = false;
			modelMessage.clear();
		}
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {
		modelForm.open = false;
	}
	Reason(reason);
	ImGui::PopID();
}

void AssetImportPanel::MaterialsImGui(TerrainMaterials& materials)
{
	if (!ImGui::CollapsingHeader("Add materials")) {
		return;
	}
	const bool busy = job.IsRunning();
	ImGui::BeginDisabled(busy);
	if (ImGui::Button("Add material...")) {
		if (std::optional<std::filesystem::path> file = ChooseFile(imageFilter, lastFolder, materialMessage, materialFailed)) {
			materialForm = MaterialForm{};
			materialForm.open = true;
			materialForm.maps = assetimport::MapsFor(*file);
			materialForm.name = assetimport::MaterialName(*file);
			materialMessage.clear();
		}
	}
	ImGui::SetItemTooltip("Choose the color (albedo) map; the other maps of the material next to it are found by their names");
	ImGui::SameLine();
	if (ImGui::Button("New set from folder...##materials")) {
		std::string error;
		if (std::optional<std::filesystem::path> folder = OpenFolderDialog(lastFolder, error)) {
			lastFolder = *folder;
			materialMessage.clear();
			materialSetForm = MaterialSetForm{};
			materialSetForm.rows = assetimport::ScanMaterials(*folder);
			if (materialSetForm.rows.empty()) {
				materialMessage = "No folder with an albedo map in " + platform::ToUtf8(*folder);
				materialFailed = true;
			}
			else {
				materialSetForm.open = true;
				materialSetForm.folder = *folder;
				materialSetForm.id = assetimport::SetId(platform::FileNameUtf8(*folder));
				materialSetForm.existingIds = materials.SetIds();
				materialSetForm.fallback = materialSetForm.rows[0].name;
				for (size_t i = materialsets::maxMaterials; i < materialSetForm.rows.size(); i++) {
					materialSetForm.rows[i].include = false;
				}
			}
		}
		else if (!error.empty()) {
			materialMessage = error;
			materialFailed = true;
		}
	}
	ImGui::SetItemTooltip("A new texture set from a folder: each subfolder (or the folder itself) with an albedo map is a material");
	ImGui::EndDisabled();
	if (busy) {
		ImGui::SameLine();
		ImGui::TextDisabled("Copying...");
	}
	if (materialForm.open) {
		MaterialFormImGui(materials);
	}
	if (materialSetForm.open) {
		MaterialSetImGui(materials);
	}
	Message(materialMessage, materialFailed);
}

void AssetImportPanel::MaterialFormImGui(TerrainMaterials& materials)
{
	ImGui::PushID("materialForm");
	ImGui::SeparatorText("New material");
	utilities::InputString("Name", materialForm.name);
	ImGui::SetItemTooltip("Name in the material lists of biomes");
	ImGui::SliderFloat("Tile size", &materialForm.tileSize, 0.5f, 100.0f, "%.1f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("World units covered by one repeat of the texture (1 m = 4 units)");
	const std::vector<std::string> names = materials.Names();
	materialForm.cliff = std::clamp(materialForm.cliff, -1, static_cast<int>(names.size()) - 1);
	if (ImGui::BeginCombo("Cliff material", materialForm.cliff < 0 ? "(itself)" : names[materialForm.cliff].c_str())) {
		if (ImGui::Selectable("(itself)", materialForm.cliff < 0)) {
			materialForm.cliff = -1;
		}
		for (int i = 0; i < static_cast<int>(names.size()); i++) {
			if (ImGui::Selectable(names[i].c_str(), materialForm.cliff == i)) {
				materialForm.cliff = i;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("Material drawn on the steep slopes of this one");

	//Each map with its file; "..." chooses another, "x" drops it (the albedo is required)
	assetimport::MaterialMaps& maps = materialForm.maps;
	struct Slot { const char* label; std::filesystem::path* file; };
	const Slot slots[] = { { "Albedo", &maps.albedo }, { "Normal", &maps.normal }, { "Roughness", &maps.roughness }, { "AO", &maps.ao }, { "Height", &maps.height } };
	if (ImGui::BeginTable("maps", 3, ImGuiTableFlags_SizingStretchProp)) {
		for (const Slot& slot : slots) {
			ImGui::PushID(slot.label);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(slot.label);
			ImGui::TableNextColumn();
			if (slot.file->empty()) {
				ImGui::TextDisabled("none");
			}
			else {
				ImGui::TextUnformatted(platform::FileNameUtf8(*slot.file).c_str());
				ImGui::SetItemTooltip("%s", platform::ToUtf8(*slot.file).c_str());
			}
			ImGui::TableNextColumn();
			if (ImGui::SmallButton("...")) {
				if (std::optional<std::filesystem::path> file = ChooseFile(imageFilter, lastFolder, materialMessage, materialFailed)) {
					*slot.file = *file;
					if (slot.file == &maps.normal) {
						maps.normalIsDirectX = assetimport::Classify(*file) == assetimport::MapKind::NORMAL_DX;
					}
				}
			}
			if (!slot.file->empty() && slot.file != &maps.albedo) {
				ImGui::SameLine();
				if (ImGui::SmallButton("x")) {
					slot.file->clear();
				}
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if (!maps.normal.empty() && maps.normalIsDirectX) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
		ImGui::TextWrapped("DirectX normal map: its green channel points the other way, so the lighting of the bumps will look inverted. "
			"Choose the OpenGL (GL) normal map if there is one.");
		ImGui::PopStyleColor();
	}

	const std::string setId = materials.ActiveSet();
	const bool isDefault = setId == materialsets::defaultId;
	const bool listed = std::find(names.begin(), names.end(), materialForm.name) != names.end();
	std::string reason;
	if (materialForm.name.empty()) {
		reason = "Give the material a name";
	}
	else if (maps.albedo.empty()) {
		reason = "Choose the albedo map";
	}
	else if (listed && !isDefault) {
		reason = "The set already has a material of that name";
	}
	else if (!listed && static_cast<int>(names.size()) >= materialsets::maxMaterials) {
		reason = "The set is full (" + std::to_string(materialsets::maxMaterials) + " materials)";
	}
	else if (!materials.PendingSet().empty()) {
		reason = "Wait until the set " + materials.PendingSet() + " is loaded";
	}
	ImGui::TextDisabled("Into the set %s%s", setId.c_str(), isDefault ? " (res/textures/terrain_materials.user.json)" : "");
	if (listed && isDefault) {
		ImGui::TextDisabled("Replaces the material \"%s\" of the default set", materialForm.name.c_str());
	}

	ImGui::BeginDisabled(!reason.empty() || job.IsRunning());
	if (ImGui::Button("Add")) {
		materialsets::Set set;
		std::string error;
		if (!materialsets::ReadSet(materials.TexturesDir(), setId, set, error)) {
			materialMessage = error;
			materialFailed = true;
		}
		else {
			const std::filesystem::path folder = set.folder, listFile = assetimport::MaterialListFile(materials.TexturesDir(), setId);
			const assetimport::MaterialMaps chosen = maps;
			const std::string cliffName = materialForm.cliff < 0 ? std::string() : names[materialForm.cliff];
			TerrainMaterial material;
			material.name = materialForm.name;
			material.tileSize = materialForm.tileSize;
			material.grass = 0.0f;
			job.Start([folder, listFile, chosen, cliffName, material, setId, isDefault]() mutable {
				Result result;
				result.target = Result::Target::MATERIAL;
				result.name = material.name;
				result.setId = setId;
				material.asset = assetimport::AssetName(material.name, folder);
				glm::vec3 color(0.5f);
				assetimport::AverageColor(chosen.albedo, color);
				material.fallbackColor = color;
				material.grassColor = color;
				if (!assetimport::CopyMaterial(chosen, folder, material.asset, result.error)) {
					return result;
				}
				if (!assetimport::AppendMaterial(listFile, material, cliffName, result.error, isDefault)) {
					std::error_code ec;
					std::filesystem::remove_all(folder / material.asset, ec);
					return result;
				}
				result.ok = true;
				return result;
			});
			materialForm.open = false;
			materialMessage.clear();
		}
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {
		materialForm.open = false;
	}
	Reason(reason);
	ImGui::PopID();
}

void AssetImportPanel::ModelSetImGui(VegetationModels& models)
{
	ModelSetForm& form = modelSetForm;
	ImGui::SetNextWindowSize(ImVec2(760, 560), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("New model set", &form.open)) {
		ImGui::End();
		return;
	}
	ImGui::TextDisabled("From %s", platform::ToUtf8(form.folder).c_str());
	utilities::InputString("Set id", form.id);
	ImGui::SetItemTooltip("Folder res/vegetation/sets/<id>/ and the name in the \"Model set\" list");

	utilities::InputString("Filter", form.filter);
	std::vector<size_t> visible;
	visible.reserve(form.rows.size());
	int includedCount = 0;
	for (size_t i = 0; i < form.rows.size(); i++) {
		if (form.rows[i].include) {
			includedCount++;
		}
		if (form.filter.empty()
			|| ContainsIgnoreCase(form.rows[i].name, form.filter)
			|| ContainsIgnoreCase(platform::ToUtf8(form.rows[i].file.lexically_relative(form.folder)), form.filter)) {
			visible.push_back(i);
		}
	}
	if (ImGui::Button("Select all")) {
		for (const size_t i : visible) {
			form.rows[i].include = true;
		}
	}
	ImGui::SetItemTooltip("Applies to all rows (or matching rows when filtered)");
	ImGui::SameLine();
	if (ImGui::Button("Select none")) {
		for (const size_t i : visible) {
			form.rows[i].include = false;
		}
	}
	ImGui::SetItemTooltip("Applies to all rows (or matching rows when filtered)");
	ImGui::SameLine();
	ImGui::TextDisabled("%d of %zu selected", includedCount, form.rows.size());

	const float bottomHeight = ImGui::GetFrameHeightWithSpacing() * 7.5f;
	const float tableHeight = std::max(140.0f, ImGui::GetContentRegionAvail().y - bottomHeight);
	const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
	if (ImGui::BeginTable("rows", 5, flags, ImVec2(0.0f, tableHeight))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("File");
		ImGui::TableSetupColumn("Name");
		ImGui::TableSetupColumn("Kind");
		ImGui::TableSetupColumn("Scale");
		ImGui::TableHeadersRow();
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(visible.size()));
		while (clipper.Step()) {
			for (int rowIdx = clipper.DisplayStart; rowIdx < clipper.DisplayEnd; rowIdx++) {
				const size_t i = visible[static_cast<size_t>(rowIdx)];
				assetimport::ModelRow& row = form.rows[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::Checkbox("##use", &row.include);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(platform::ToUtf8(row.file.lexically_relative(form.folder)).c_str());
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				utilities::InputString("##name", row.name);
				ImGui::TableNextColumn();
				int kind = static_cast<int>(std::find_if(kinds, kinds + kindCount, [&](const char* k) { return row.kind == k; }) - kinds);
				kind = std::min(kind, kindCount - 1);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::Combo("##kind", &kind, kinds, kindCount)) {
					row.kind = kinds[kind];
				}
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::DragFloat("##scale", &row.scale, 0.01f, 0.01f, 100.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
	}

	//Stand-in of each kind among the included rows of that kind; a name that is no longer one is dropped
	ImGui::SeparatorText("Stand-ins");
	ImGui::TextDisabled("Drawn for model names of that kind the set lacks (plants of biomes made for another set)");
	for (int k = 0; k < kindCount; k++) {
		std::string& chosen = form.fallback[kinds[k]];
		const bool valid = std::any_of(form.rows.begin(), form.rows.end(),
			[&](const assetimport::ModelRow& r) { return r.include && r.kind == kinds[k] && r.name == chosen; });
		if (!valid) {
			chosen.clear();
		}
		if (ImGui::BeginCombo(kinds[k], chosen.empty() ? "(none)" : chosen.c_str())) {
			if (ImGui::Selectable("(none)", chosen.empty())) {
				chosen.clear();
			}
			for (size_t i = 0; i < form.rows.size(); i++) {
				const assetimport::ModelRow& r = form.rows[i];
				if (r.include && r.kind == kinds[k]) {
					ImGui::PushID(static_cast<int>(i));
					if (ImGui::Selectable(r.name.c_str(), r.name == chosen)) {
						chosen = r.name;
					}
					ImGui::PopID();
				}
			}
			ImGui::EndCombo();
		}
	}

	std::string reason = SetIdProblem(form.id, form.existingIds);
	if (reason.empty()) {
		reason = RowsProblem(form.rows);
	}
	ImGui::BeginDisabled(!reason.empty() || job.IsRunning());
	if (ImGui::Button("Create")) {
		std::map<std::string, std::string> fallback;
		for (const auto& [kind, name] : form.fallback) {
			if (!name.empty()) {
				fallback[kind] = name;
			}
		}
		const std::filesystem::path vegetationDir = models.ResourceDir();
		job.Start([vegetationDir, id = form.id, rows = form.rows, fallback]() {
			Result result;
			result.target = Result::Target::MODEL_SET;
			result.setId = id;
			result.ok = assetimport::WriteModelSet(vegetationDir, id, rows, fallback, result.error);
			return result;
		});
		form.open = false;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {
		form.open = false;
	}
	Reason(reason);
	ImGui::End();
}

void AssetImportPanel::MaterialSetImGui(TerrainMaterials& materials)
{
	MaterialSetForm& form = materialSetForm;
	ImGui::SetNextWindowSize(ImVec2(760, 480), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("New texture set", &form.open)) {
		ImGui::End();
		return;
	}
	ImGui::TextDisabled("From %s", platform::ToUtf8(form.folder).c_str());
	utilities::InputString("Set id", form.id);
	ImGui::SetItemTooltip("Folder res/textures/sets/<id>/ and the name in the \"Texture set\" list");

	const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
	int included = 0;
	if (ImGui::BeginTable("rows", 5, flags, ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing() * 5.0f))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Folder");
		ImGui::TableSetupColumn("Name");
		ImGui::TableSetupColumn("Tile size");
		ImGui::TableSetupColumn("Maps", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableHeadersRow();
		for (size_t i = 0; i < form.rows.size(); i++) {
			assetimport::MaterialRow& row = form.rows[i];
			ImGui::PushID(static_cast<int>(i));
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::Checkbox("##use", &row.include);
			included += row.include ? 1 : 0;
			ImGui::TableNextColumn();
			const std::filesystem::path relative = row.folder.lexically_relative(form.folder);
			ImGui::TextUnformatted(relative == "." ? "(this folder)" : platform::ToUtf8(relative).c_str());
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			utilities::InputString("##name", row.name);
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragFloat("##tile", &row.tileSize, 0.1f, 0.5f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::TableNextColumn();
			//A letter per map found: Albedo, Normal, Roughness, Occlusion, Height
			const assetimport::MaterialMaps& m = row.maps;
			const std::string letters = std::string("A") + (m.normal.empty() ? "-" : "N") + (m.roughness.empty() ? "-" : "R")
				+ (m.ao.empty() ? "-" : "O") + (m.height.empty() ? "-" : "H");
			ImGui::TextUnformatted(letters.c_str());
			ImGui::SetItemTooltip("Albedo: %s\nNormal: %s\nRoughness: %s\nAO: %s\nHeight: %s",
				platform::FileNameUtf8(m.albedo).c_str(), platform::FileNameUtf8(m.normal).c_str(), platform::FileNameUtf8(m.roughness).c_str(),
				platform::FileNameUtf8(m.ao).c_str(), platform::FileNameUtf8(m.height).c_str());
			if (m.normalIsDirectX) {
				ImGui::SameLine();
				ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "DX");
				ImGui::SetItemTooltip("Only a DirectX normal map: the lighting of the bumps will look inverted");
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	ImGui::Combo("Resolution", &form.resolution, resolutionNames, static_cast<int>(sizeof(resolutions) / sizeof(resolutions[0])));
	ImGui::SetItemTooltip("Size of the texture layers; every map is scaled to it (lower = less video memory, faster loading)");
	const bool fallbackValid = std::any_of(form.rows.begin(), form.rows.end(),
		[&](const assetimport::MaterialRow& r) { return r.include && r.name == form.fallback; });
	if (!fallbackValid) {
		const auto first = std::find_if(form.rows.begin(), form.rows.end(), [](const assetimport::MaterialRow& r) { return r.include; });
		form.fallback = first == form.rows.end() ? std::string() : first->name;
	}
	if (ImGui::BeginCombo("Fallback", form.fallback.c_str())) {
		for (size_t i = 0; i < form.rows.size(); i++) {
			const assetimport::MaterialRow& r = form.rows[i];
			if (r.include) {
				ImGui::PushID(static_cast<int>(i));
				if (ImGui::Selectable(r.name.c_str(), r.name == form.fallback)) {
					form.fallback = r.name;
				}
				ImGui::PopID();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("Drawn for material numbers past the set (biomes made for a set with more materials)");

	std::string reason = SetIdProblem(form.id, form.existingIds);
	if (reason.empty()) {
		reason = RowsProblem(form.rows);
	}
	if (reason.empty() && included > materialsets::maxMaterials) {
		reason = "A set holds at most " + std::to_string(materialsets::maxMaterials) + " materials (" + std::to_string(included) + " included)";
	}
	ImGui::BeginDisabled(!reason.empty() || job.IsRunning());
	if (ImGui::Button("Create")) {
		const std::filesystem::path texturesDir = materials.TexturesDir();
		job.Start([texturesDir, id = form.id, rows = form.rows, fallback = form.fallback, resolution = resolutions[form.resolution]]() {
			Result result;
			result.target = Result::Target::MATERIAL_SET;
			result.setId = id;
			result.ok = assetimport::WriteMaterialSet(texturesDir, id, rows, fallback, resolution, result.error);
			return result;
		});
		form.open = false;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {
		form.open = false;
	}
	Reason(reason);
	ImGui::End();
}
