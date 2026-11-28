#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "glm/glm.hpp"
#include "imgui.h"

#include "Camera.h"
#include "ExportManifest.h"
#include "PackPicker.h"
#include "PlacesPanel.h"
#include "Preset.h"
#include "PresetPanel.h"

//The Presets tab of a generating mode (TerrainGen with WorldConfig, Noise heightmap with NoiseMapConfig): presets of the parameters,
//optionally with the map position, named places and loading the parameters of an export pack. The mode keeps the parameters and the map;
//this keeps the panels and reports what has to change through Actions
template<typename Config>
class WorldPresetsSection
{
public:
	//What the mode does on request
	struct Actions {
		//Replaces the parameters and regenerates (an erosion waiting to start is dropped)
		std::function<void(const Config&)> apply;
		//Moves the map to a position and the camera above it (preset or pack with a position)
		std::function<void(glm::ivec2 offset, Camera& camera)> goToMap;
		//Moves the partial map to the position of a place, the camera is set by the place (the infinite world needs only the camera)
		std::function<void(glm::ivec2 offset)> moveMap;
	};

	//@param _packMode - mode name written in the export packs of the mode; packs of another mode are refused
	//@param _positionTooltip - tooltip of the "Map position" checkbox
	WorldPresetsSection(std::filesystem::path presetFolder, std::filesystem::path placesFile, std::filesystem::path packFolder, std::string _packMode,
		std::string _positionTooltip)
		: presets(std::move(presetFolder)), places(std::move(placesFile)), packs(std::move(packFolder)), packMode(std::move(_packMode)),
		positionTooltip(std::move(_positionTooltip))
	{
	}

	//The content of the tab
	//@param config - the current parameters, saved by a preset
	//@param placeOffset - map offset of the current view (under the camera in the infinite world, where leaving it puts the map)
	//@param modelScale - world units of the camera per unit of the maps
	void ImGuiDraw(Camera& camera, const Config& config, glm::ivec2 placeOffset, float modelScale, const Actions& actions)
	{
		PresetsImGui(camera, config, placeOffset, actions);

		ImGui::SeparatorText("Places");
		const auto here = [&](const std::string& name) {
			places::Place place;
			place.name = name;
			place.camera = camera.GetPosition() / modelScale;
			place.yaw = camera.GetYaw();
			place.pitch = camera.GetPitch();
			place.mapOffset = placeOffset;
			return place;
		};
		if (const std::optional<places::Place> place = places.ImGuiDraw(here)) {
			actions.moveMap(place->mapOffset);
			camera.SetView(place->camera * modelScale, place->yaw, place->pitch);
		}

		ImGui::SeparatorText("Export packs");
		if (const std::optional<exportpack::PackSource> source = packs.ImGuiDraw()) {
			LoadPack(*source, camera, actions);
		}
	}

private:
	void PresetsImGui(Camera& camera, const Config& config, glm::ivec2 placeOffset, const Actions& actions)
	{
		std::string error;
		switch (presets.ImGuiDraw()) {
		case PresetPanel::Action::SAVE: {
			const std::optional<glm::ivec2> offset = savePosition ? std::optional<glm::ivec2>(placeOffset) : std::nullopt;
			if (preset::Save(presets.SavePath(), config, offset, error)) {
				presets.ReportSaved();
			}
			else {
				presets.ReportError(error);
			}
			break;
		}
		case PresetPanel::Action::LOAD: {
			Config loaded;
			std::optional<glm::ivec2> offset;
			if (preset::Load(presets.LoadPath(), loaded, offset, error)) {
				actions.apply(loaded);
				if (savePosition && offset) {
					actions.goToMap(*offset, camera);
				}
				presets.ReportLoaded();
			}
			else {
				presets.ReportError(error);
			}
			break;
		}
		case PresetPanel::Action::NONE:
			break;
		}
		ImGui::Checkbox("Map position", &savePosition);
		ImGui::SetItemTooltip("%s", positionTooltip.c_str());
	}

	void LoadPack(const exportpack::PackSource& source, Camera& camera, const Actions& actions)
	{
		if (source.mode != packMode) {
			packs.ReportError("The pack was made in the " + source.mode + " mode");
			return;
		}
		if (source.generation.empty()) {
			packs.ReportError("The pack has no generation parameters");
			return;
		}
		if (!preset::ValidMapOffset(source.worldOrigin)) {
			packs.ReportError("The world position of the pack is out of range");
			return;
		}
		Config loaded;
		std::string error;
		if (!preset::FromJson(source.generation, loaded, error)) {
			packs.ReportError("Generation parameters: " + error);
			return;
		}
		actions.apply(loaded);
		actions.goToMap(source.worldOrigin, camera);
		packs.ReportLoaded();
	}

	PresetPanel presets;
	PlacesPanel places;
	PackPicker packs;
	std::string packMode;
	std::string positionTooltip;
	//Presets are saved with the map position and loading one with a position moves the map there
	bool savePosition = true;
};
