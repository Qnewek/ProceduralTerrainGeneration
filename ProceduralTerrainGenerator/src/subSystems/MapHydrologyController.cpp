#include "MapHydrologyController.h"

#include <chrono>
#include <exception>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "glm/glm.hpp"
#include "imgui.h"

#include "RiverSettingsPanel.h"

void MapHydrologyController::Reset()
{
	network.reset();
	riverMap.Clear();
	stale = true;
}

void MapHydrologyController::ReuploadWater(float metresPerUnit)
{
	if (!network) {
		return;
	}
	try {
		UploadWater(metresPerUnit);
	}
	catch (const std::bad_alloc&) {
		riverMap.Clear();
	}
}

void MapHydrologyController::UploadWater(float metresPerUnit)
{
	if (!network || !network->error.empty()) {
		riverMap.Clear();
		return;
	}
	std::vector<hydrology::WaterVertex> vertices = network->water;
	const float toUnits = hydrology::mapMetresPerHeight / metresPerUnit;
	//Heights of the map units the view draws, so the shader gets the slope of what it shows
	for (hydrology::WaterVertex& v : vertices) {
		v.level *= toUnits;
		v.slope *= toUnits;
		v.foam *= toUnits;
	}
	riverMap.Upload(network->network, vertices);
}

bool MapHydrologyController::Update(uint64_t mapVersion, bool hasMap, const std::function<HeightField()>& workingMetres, double pixelMetres,
	std::optional<float> seaLevelMetres, float metresPerUnit)
{
	bool changed = false;
	if (std::optional<RiverResult> result = job.TryTake()) {
		//A network of an older map is dropped; stale is set then, so a new one starts below
		if (result->version == mapVersion && On()) {
			network = std::make_shared<const hydrology::MapRivers>(std::move(result->rivers));
			computeMs = result->ms;
			UploadWater(metresPerUnit);
			changed = true;
		}
	}
	if (!stale || job.IsRunning()) {
		return changed;
	}
	stale = false;
	if (!On() || !hasMap) {
		riverMap.Clear();
		if (network) {
			changed = true;
		}
		network.reset();
		return changed;
	}
	try {
		job.Start([metres = workingMetres(), pixel = pixelMetres, sea = seaLevelMetres, config = this->config, mapVersion](const auto& cancel) {
			RiverResult result;
			result.version = mapVersion;
			auto start = std::chrono::steady_clock::now();
			//An exception would come back in future.get() on the main thread and end the app
			try {
				result.rivers = hydrology::ComputeOnMap(metres, pixel, sea, config, cancel.get());
			}
			catch (const std::bad_alloc&) {
				result.rivers = hydrology::MapRivers();
				result.rivers.error = "Not enough memory for the river network";
			}
			catch (const std::exception& e) {
				result.rivers = hydrology::MapRivers();
				result.rivers.error = std::string("River network failed: ") + e.what();
			}
			result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			return result;
		});
	}
	catch (const std::bad_alloc&) {
		auto failed = std::make_shared<hydrology::MapRivers>();
		failed->error = "Not enough memory for the river network";
		network = std::move(failed);
		riverMap.Clear();
	}
	catch (const std::exception& e) {
		auto failed = std::make_shared<hydrology::MapRivers>();
		failed->error = std::string("River network failed: ") + e.what();
		network = std::move(failed);
		riverMap.Clear();
	}
	return changed;
}

bool MapHydrologyController::ImGuiDraw()
{
	ImGui::SeparatorText("Rivers and lakes");
	bool on = On();
	bool changed = false;
	if (ImGui::Checkbox("Rivers and lakes", &on)) {
		config.method = on ? rivers::Method::REGION : rivers::Method::NONE;
		changed = true;
	}
	ImGui::SetItemTooltip("Water flowing over the working copy (not carved into it); computed again in the background after every change");
	if (!on) {
		return changed;
	}
	//Lengths in map pixels, heights of the network are metres / mapMetresPerHeight; every change computes the network again
	riverpanel::Units units;
	units.lengthShort = "px";
	units.lengthName = "pixels";
	units.heightToShown = hydrology::mapMetresPerHeight;
	units.heightFormat = "%.2f m";
	units.surfaceDropMax = 5.0f;
	units.lakeDepthMax = 20.0f;
	units.sourceAreaMin = 1.0e3f;
	units.applyOnRelease = true;
	units.carved = false;
	//regionSize is not used here, but the project file checks it against the cell size (Preset.cpp)
	changed |= riverpanel::CellSize(config, units);
	changed |= riverpanel::NetworkSettings(config, units);

	if (job.IsRunning()) {
		ImGui::TextDisabled("Computing...");
	}
	else if (network && !network->error.empty()) {
		ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "%s", network->error.c_str());
	}
	if (network && network->error.empty()) {
		const hydrology::Network& n = network->network;
		riverpanel::NetworkStats(n.riverCells, n.lakes, n.lakeCells, computeMs, glm::ivec2(n.rivers.GetWidth(), n.rivers.GetHeight()));
	}
	return changed;
}

void MapHydrologyController::FillExport(ExportPanel::Pack& pack, float pixelMetres) const
{
	//Rivers and lakes of the network shown: positions in map texels, levels in metres / mapMetresPerHeight
	if (!Current()) {
		pack.riverWaterMissing = "Rivers and lakes: wait until the river network is computed.";
	}
	else if (On() && network && !network->water.empty()) {
		pack.riverWater = [net = network, pixelMetres] {
			std::vector<glm::vec3> triangles;
			triangles.reserve(net->water.size());
			for (const hydrology::WaterVertex& v : net->water) {
				triangles.emplace_back(v.x * pixelMetres, v.level * hydrology::mapMetresPerHeight, v.y * pixelMetres);
			}
			return triangles;
		};
	}
}
