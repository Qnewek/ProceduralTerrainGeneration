#include "RenderPanels.h"

#include <algorithm>
#include <string>

#include "imgui.h"

#include "ModelSets.h"
#include "TerrainMaterials.h"

namespace
{
	//Choice of the material set; the choice is kept in modelsets::settingsFile for the next start
	void TextureSetCombo(TerrainMaterials& m)
	{
		static std::string error;
		const std::string& shown = m.PendingSet().empty() ? m.ActiveSet() : m.PendingSet();
		if (ImGui::BeginCombo("Texture set", shown.c_str())) {
			//Read while open: a set copied into res/textures/sets/ shows up without a restart
			for (const std::string& id : m.SetIds()) {
				const bool selected = id == shown;
				if (ImGui::Selectable(id.c_str(), selected) && !selected) {
					error.clear();
					if (m.SwitchSet(id, error)) {
						modelsets::Settings settings = modelsets::ReadSettings(modelsets::settingsFile);
						settings.textureSet = id;
						if (!modelsets::WriteSettings(modelsets::settingsFile, settings, error)) {
							error = "The set is used, but not kept for the next start: " + error;
						}
					}
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("Biomes keep material numbers: a number the set lacks draws its fallback material");
		if (!m.PendingSet().empty()) {
			ImGui::TextDisabled("Loading %s...", m.PendingSet().c_str());
		}
		if (!error.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.4f, 1.0f));
			ImGui::TextWrapped("%s", error.c_str());
			ImGui::PopStyleColor();
		}
	}
}

void RenderPanels::MaterialSettings(TerrainMaterials& m)
{
	const std::vector<TerrainMaterial>& materials = m.materials;
	if (materials.empty()) {
		ImGui::TextWrapped("The material list (res/textures/terrain_materials.json) could not be read.");
		return;
	}
	TextureSetCombo(m);
	const int loadedCount = static_cast<int>(std::count_if(materials.begin(), materials.end(), [](const TerrainMaterial& t) { return t.loaded; }));
	ImGui::Text("Textures: %d of %d materials, %d px", loadedCount, static_cast<int>(materials.size()), m.layerSize);
	if (loadedCount < static_cast<int>(materials.size()) && m.ActiveSet() == materialsets::defaultId) {
		ImGui::TextWrapped("Missing textures show as flat colors. Download them with: python tools/fetch_textures.py");
	}
	else if (loadedCount < static_cast<int>(materials.size())) {
		ImGui::TextWrapped("Missing textures show as flat colors: each material needs albedo.jpg (or .png) in res/textures/sets/%s/<asset>/",
			m.ActiveSet().c_str());
	}
	ImGui::Text("Fallback for numbers past the list: %s", materials[std::clamp(m.Fallback(), 0, static_cast<int>(materials.size()) - 1)].name.c_str());
	ImGui::TextWrapped("Shown in the TEXTURED display mode. With biomes each biome chooses its materials (biome table); "
		"without them the whole terrain has the material below.");

	//Every change of the block settings uploads the uniform block again before the next frame
	bool& outdated = m.blockOutdated;
	if (ImGui::BeginCombo("Material", materials[m.previewMaterial].name.c_str())) {
		for (int i = 0; i < static_cast<int>(materials.size()); i++) {
			const bool selected = i == m.previewMaterial;
			std::string label = materials[i].name + (materials[i].loaded ? "" : " (no textures)");
			if (ImGui::Selectable(label.c_str(), selected)) {
				m.previewMaterial = i;
				outdated = true;
			}
			if (selected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	if (ImGui::SliderFloat("Texture scale", &m.textureScale, 0.1f, 10.0f, "%.2f", ImGuiSliderFlags_Logarithmic)) {
		m.textureScale = std::max(m.textureScale, 0.01f);
		outdated = true;
	}
	if (ImGui::SliderFloat("Normal strength", &m.normalStrength, 0.0f, 2.0f)) {
		outdated = true;
	}

	ImGui::SeparatorText("Cliffs");
	if (ImGui::DragFloatRange2("Cliff slope", &m.cliffSlopeStart, &m.cliffSlopeEnd, 0.2f, 0.0f, 90.0f, "%.1f deg", nullptr, ImGuiSliderFlags_AlwaysClamp)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Slopes over which each material gives way to its cliff material (terrain_materials.json):\n"
		"none below the first angle, all of it above the second");

	ImGui::SeparatorText("Blending");
	if (ImGui::Checkbox("Height-based blending", &m.heightBlending)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Where materials meet, the higher parts of each texture (stones, clumps) show through the other one,\n"
		"instead of a plain crossfade");
	ImGui::BeginDisabled(!m.heightBlending);
	if (ImGui::SliderFloat("Height influence", &m.heightInfluence, 0.0f, 1.0f)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("How much the texture height counts against the material weight; 0 = only the weights");
	if (ImGui::SliderFloat("Blend depth", &m.blendDepth, 0.01f, 0.5f, "%.3f", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Width of the transition: small = sharp edges around stones, large = soft");
	ImGui::EndDisabled();

	ImGui::SeparatorText("Projection and lighting");
	if (ImGui::DragFloatRange2("Triplanar slope", &m.triplanarStart, &m.triplanarEnd, 0.2f, 0.0f, 90.0f, "%.1f deg", nullptr, ImGuiSliderFlags_AlwaysClamp)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Slopes over which the textures are also projected from the sides, so steep rock is not stretched.\n"
		"Below the first angle only the projection from above (cheapest)");
	if (ImGui::SliderFloat("Specular", &m.specularStrength, 0.0f, 2.0f)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Strength of the sun highlights; smooth materials (low roughness) shine more and sharper");

	ImGui::SeparatorText("Anti-tiling");
	if (ImGui::Checkbox("Anti-tiling", &m.antiTiling)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Hides the repeats of the textures: a second texture scale with distance,\n"
		"average colors far away and large-scale brightness/hue variation");
	ImGui::BeginDisabled(!m.antiTiling);
	if (ImGui::SliderFloat("Far scale", &m.farUvScale, 0.05f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Size of the second texture scale relative to the first (0.27 = 3.7 times larger repeats)");
	if (ImGui::SliderFloat("Far mix", &m.farUvMix, 0.0f, 1.0f)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Share of the second scale far away; costs a second texture read beyond the first distance");
	if (ImGui::DragFloatRange2("Far distance", &m.farUvStart, &m.farUvEnd, 1.0f, 0.0f, 5000.0f, "%.0f", nullptr, ImGuiSliderFlags_AlwaysClamp)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Distance (world units) over which the second scale is mixed in");
	if (ImGui::DragFloatRange2("Average distance", &m.averageStart, &m.averageEnd, 5.0f, 0.0f, 20000.0f, "%.0f", nullptr, ImGuiSliderFlags_AlwaysClamp)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Distance over which the materials fade into their average colors; beyond it the textures are not read");
	if (ImGui::SliderFloat("Macro variation", &m.macroStrength, 0.0f, 0.5f)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Brightness and hue variation over large areas; 0 = off");
	if (ImGui::SliderFloat("Macro size", &m.macroSize, 10.0f, 2000.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic)) {
		outdated = true;
	}
	ImGui::SetItemTooltip("Wavelength of the macro variation in world units");
	ImGui::EndDisabled();
}
