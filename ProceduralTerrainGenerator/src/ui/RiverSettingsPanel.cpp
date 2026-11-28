#include "RiverSettingsPanel.h"

#include <algorithm>
#include <string>

#include "imgui.h"

namespace riverpanel {
	bool CellSize(rivers::RiverConfig& config, const Units& units)
	{
		const int cellSizes[] = { 4, 8, 16, 32 };
		const char* cellNames[] = { "4", "8", "16", "32" };
		int cellIndex = 1;
		for (int i = 0; i < IM_ARRAYSIZE(cellSizes); i++) {
			cellIndex = cellSizes[i] == config.cellSize ? i : cellIndex;
		}
		bool changed = false;
		if (ImGui::Combo("Cell size", &cellIndex, cellNames, IM_ARRAYSIZE(cellNames))) {
			config.cellSize = cellSizes[cellIndex];
			//Region between 16 and 2048 cells (Preset.cpp)
			config.regionSize = std::clamp(config.regionSize, 16 * config.cellSize, 2048 * config.cellSize);
			changed = true;
		}
		ImGui::SetItemTooltip("Map %s between samples of the terrain the water flows over", units.lengthName);
		return changed;
	}

	bool NetworkSettings(rivers::RiverConfig& config, const Units& units)
	{
		bool changed = false;
		//A moved slider counts at once, or with applyOnRelease once it is let go
		const auto changedBy = [&](bool moved) { changed |= units.applyOnRelease ? ImGui::IsItemDeactivatedAfterEdit() : moved; };
		const std::string length = std::string("%.1f ") + units.lengthShort;
		const std::string area = std::string("%.3g ") + units.lengthShort + "^2";

		changedBy(ImGui::SliderFloat("Source area", &config.sourceArea, units.sourceAreaMin, 1.0e7f, area.c_str(),
			ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic));
		ImGui::SetItemTooltip("Area that has to drain through a place for a river to start there; less = more rivers");
		changedBy(ImGui::SliderFloat("Min half width", &config.minHalfWidth, 0.5f, 32.0f, length.c_str(), ImGuiSliderFlags_AlwaysClamp));
		changedBy(ImGui::SliderFloat("Max half width", &config.maxHalfWidth, 0.5f, 128.0f, length.c_str(), ImGuiSliderFlags_AlwaysClamp));
		config.maxHalfWidth = std::max(config.maxHalfWidth, config.minHalfWidth);
		ImGui::SetItemTooltip("Rivers widen with the square root of the drained area, from the min at the source up to this");
		changedBy(ImGui::SliderFloat("Meander", &config.meander, 0.0f, 64.0f, length.c_str(), ImGuiSliderFlags_AlwaysClamp));
		ImGui::SetItemTooltip("Amplitude of the bends added to the course");
		changedBy(ImGui::SliderInt("Smoothing", &config.smoothing, 0, 32, "%d", ImGuiSliderFlags_AlwaysClamp));
		ImGui::SetItemTooltip("Passes smoothing the staircase of the sampling grid out of the courses");

		float drop = config.surfaceDrop * units.heightToShown;
		const bool dropMoved = ImGui::SliderFloat("Surface drop", &drop, 0.0f, units.surfaceDropMax, units.heightFormat, ImGuiSliderFlags_AlwaysClamp);
		if (dropMoved) {
			config.surfaceDrop = drop / units.heightToShown;
		}
		changedBy(dropMoved);
		ImGui::SetItemTooltip("How far below the terrain of its course the water surface of a river lies");
		float lakeDepth = config.minLakeDepth * units.heightToShown;
		const bool depthMoved = ImGui::SliderFloat("Min lake depth", &lakeDepth, 0.0f, units.lakeDepthMax, units.heightFormat, ImGuiSliderFlags_AlwaysClamp);
		if (depthMoved) {
			config.minLakeDepth = lakeDepth / units.heightToShown;
		}
		changedBy(depthMoved);
		ImGui::SetItemTooltip(units.carved ? "A filled depression deeper than this is a lake; rivers cross lakes without a channel"
			: "A filled depression deeper than this is a lake");
		changedBy(ImGui::SliderFloat("Min lake area", &config.minLakeArea, 0.0f, 1.0e6f, area.c_str(), ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic));
		ImGui::SetItemTooltip("Smaller lakes are dropped (their place is land); 0 = keep every lake");
		return changed;
	}

	void NetworkStats(int riverCells, int lakes, int lakeCells, double ms, glm::ivec2 cells)
	{
		ImGui::Text("River cells: %d, lakes: %d (%d cells)", riverCells, lakes, lakeCells);
		ImGui::Text("Computed in %.0f ms (%d x %d cells)", ms, cells.x, cells.y);
	}
}
