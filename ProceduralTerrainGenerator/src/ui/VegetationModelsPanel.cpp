#include "RenderPanels.h"

#include <algorithm>
#include <cstdint>
#include <string>

#include "imgui.h"

#include "ModelSets.h"
#include "VegetationModels.h"

namespace
{
	//Choice of the model set; the choice is kept in modelsets::settingsFile for the next start
	void ModelSetCombo(VegetationModels& vm)
	{
		static std::string error;
		if (ImGui::BeginCombo("Model set", vm.ActiveSet().c_str())) {
			//Read while open: a set copied into res/vegetation/sets/ shows up without a restart
			for (const std::string& id : vm.SetIds()) {
				const bool active = id == vm.ActiveSet();
				if (ImGui::Selectable(id.c_str(), active) && !active) {
					error.clear();
					if (vm.SwitchSet(id, error)) {
						modelsets::Settings settings = modelsets::ReadSettings(modelsets::settingsFile);
						settings.modelSet = id;
						if (!modelsets::WriteSettings(modelsets::settingsFile, settings, error)) {
							error = "The set is used, but not kept for the next start: " + error;
						}
					}
				}
				if (active) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("Plants of biomes name their models: a name the set lacks is drawn by the set's stand-in of its kind");
		if (!error.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.4f, 1.0f));
			ImGui::TextWrapped("%s", error.c_str());
			ImGui::PopStyleColor();
		}
	}
}

void RenderPanels::VegetationModelList(VegetationModels& vm, const LightSource& light)
{
	using State = VegetationModels::State;
	using Model = VegetationModels::Model;
	const std::vector<Model>& models = vm.models;
	if (models.empty()) {
		ImGui::TextWrapped("The model list (res/vegetation/vegetation_models.json) could not be read.");
		return;
	}
	ModelSetCombo(vm);
	const int ready = static_cast<int>(std::count_if(models.begin(), models.end(), [](const Model& m) { return m.state == State::READY; }));
	const int missing = static_cast<int>(std::count_if(models.begin(), models.end(), [](const Model& m) { return m.state == State::MISSING; }));
	ImGui::Text("Models: %d of %d ready", ready, static_cast<int>(models.size()));
	if (vm.LoadingCount() > 0) {
		ImGui::SameLine();
		ImGui::TextDisabled("(%d loading; the first load builds the levels of detail)", vm.LoadingCount());
	}
	if (missing > 0 && vm.ActiveSet() == modelsets::defaultId) {
		ImGui::TextWrapped("%d models are not downloaded. Download them with: python tools/fetch_models.py", missing);
	}
	else if (missing > 0) {
		ImGui::TextWrapped("%d models have no glTF file in res/vegetation/sets/%s/models/ (the Load column names the file)", missing,
			vm.ActiveSet().c_str());
	}

	VegetationModels::Preview& p = *vm.preview;
	if (ImGui::BeginTable("models", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
		ImGui::TableSetupColumn("Model");
		ImGui::TableSetupColumn("Variants");
		ImGui::TableSetupColumn("Levels (triangles)");
		ImGui::TableSetupColumn("Load");
		ImGui::TableHeadersRow();
		for (int i = 0; i < static_cast<int>(models.size()); i++) {
			const Model& model = models[i];
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::Selectable(model.name.c_str(), p.selected == i, ImGuiSelectableFlags_SpanAllColumns)) {
				p.selected = i;
				p.variant = 0;
			}
			ImGui::TableNextColumn();
			if (model.state == State::READY) {
				ImGui::Text("%d", static_cast<int>(model.variants.size()));
				ImGui::TableNextColumn();
				//Levels of the first variant; the others are alike
				std::string levels;
				for (const vegetation::Lod& lod : model.variants[0].lods) {
					levels += (levels.empty() ? "" : " / ") + std::to_string(lod.triangles);
				}
				ImGui::TextUnformatted(levels.c_str());
				ImGui::TableNextColumn();
				ImGui::Text("%.0f ms%s", model.loadMs, model.fromCache ? "" : " *");
			}
			else {
				ImGui::TextDisabled("%s", VegetationModels::StateName(model.state));
				if (!model.error.empty()) {
					ImGui::SetItemTooltip("%s", model.error.c_str());
				}
				ImGui::TableNextColumn();
				ImGui::TableNextColumn();
			}
		}
		ImGui::EndTable();
	}
	ImGui::TextDisabled("* levels built now and cached in res/vegetation/cache");

	const Model& model = models[p.selected];
	ImGui::SeparatorText(("Preview: " + model.name).c_str());
	if (model.state == State::READY) {
		const int variantCount = static_cast<int>(model.variants.size());
		p.variant = std::clamp(p.variant, 0, variantCount - 1);
		if (variantCount > 1) {
			ImGui::SliderInt("Variant", &p.variant, 0, variantCount - 1);
		}
		const vegetation::Variant& variant = model.variants[p.variant];
		const int lodCount = static_cast<int>(variant.lods.size());
		p.lod = std::clamp(p.lod, 0, lodCount - 1);
		for (int l = 0; l < lodCount; l++) {
			if (l > 0) {
				ImGui::SameLine();
			}
			ImGui::RadioButton(("LOD " + std::to_string(l)).c_str(), &p.lod, l);
		}
		ImGui::SameLine();
		ImGui::Text("%u of %zu triangles", variant.lods[p.lod].triangles, variant.sourceTriangles);
		const glm::vec3 size = variant.boundsMax - variant.boundsMin;
		ImGui::Text("Size %.2f x %.2f x %.2f m, %d materials", size.x, size.y, size.z, static_cast<int>(model.materials.size()));
		if (ImGui::IsItemHovered()) {
			std::string list;
			for (const vegetation::Material& m : model.materials) {
				list += m.name + (m.foliage ? " (foliage" : " (surface") + (m.alphaTest ? ", alpha)" : ")") + "\n";
			}
			ImGui::SetTooltip("%s", list.c_str());
		}
	}
	ImGui::Checkbox("Rotate", &p.autoRotate);
	ImGui::SameLine();
	ImGui::Checkbox("Wireframe", &p.wireframe);
	ImGui::SliderFloat("Normal strength", &vm.normalStrength, 0.0f, 2.0f);
	ImGui::SliderFloat("Specular", &vm.specularStrength, 0.0f, 1.0f);

	const float side = std::min(ImGui::GetContentRegionAvail().x, static_cast<float>(VegetationModels::PreviewSize()));
	//An invisible button under the image, so dragging it turns the model
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("preview", ImVec2(side, side));
	if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
		const ImVec2 delta = ImGui::GetIO().MouseDelta;
		p.yaw -= delta.x * 0.01f;
		p.pitch = std::clamp(p.pitch + delta.y * 0.01f, -1.2f, 1.4f);
		p.autoRotate = false;
	}
	if (ImGui::IsRectVisible(corner, ImVec2(corner.x + side, corner.y + side))) {
		vm.DrawPreview(light, ImGui::GetTime());
	}
	else {
		p.lastTime = ImGui::GetTime();
	}
	ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(p.color)), corner,
		ImVec2(corner.x + side, corner.y + side), ImVec2(0, 1), ImVec2(1, 0));
}
