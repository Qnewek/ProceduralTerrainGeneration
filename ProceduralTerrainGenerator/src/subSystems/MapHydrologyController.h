#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "ExportPanel.h"
#include "GenerationJob.h"
#include "Grid.h"
#include "Hydrology.h"
#include "RiverConfig.h"
#include "RiverMap.h"

//Rivers and lakes of the working copy (hydrology::ComputeOnMap), computed on a background thread after every change; not carved
class MapHydrologyController
{
public:
	bool On() const { return config.method == rivers::Method::REGION; }
	//The river network shown belongs to the map as it is now (none wanted, or computed after its last change)
	bool Current() const { return !On() || (!stale && !job.IsRunning()); }
	const RiverMap* MapForDraw() const { return On() && riverMap.Ready() ? &riverMap : nullptr; }
	const rivers::RiverConfig& Config() const { return config; }
	const std::shared_ptr<const hydrology::MapRivers>& Network() const { return network; }

	void Reset();
	void MarkStale() { stale = true; }
	void SetConfig(const rivers::RiverConfig& _config) { config = _config; stale = true; }
	//Water of the network to the GPU, levels in map units (drops the water on bad_alloc so replacing the map never throws)
	void ReuploadWater(float metresPerUnit);

	//Takes a finished network and starts a new one when the map changed; called every frame
	//@return true if the active river network changed (installed or cleared), so plants can follow
	bool Update(uint64_t mapVersion, bool hasMap, const std::function<HeightField()>& workingMetres, double pixelMetres,
		std::optional<float> seaLevelMetres, float metresPerUnit);
	//The Rivers and lakes section of the Edit tab
	//@return true if the settings changed
	bool ImGuiDraw();
	void FillExport(ExportPanel::Pack& pack, float pixelMetres) const;

private:
	struct RiverResult {
		hydrology::MapRivers rivers;
		uint64_t version = 0;	//mapVersion when the computation started
		double ms = 0.0;
	};

	void UploadWater(float metresPerUnit);

	rivers::RiverConfig config;		//method NONE = off, REGION = on
	GenerationJob<RiverResult> job;
	//Heights in metres / hydrology::mapMetresPerHeight; shared (never changed in place) so the placement of plants reads it without a copy
	std::shared_ptr<const hydrology::MapRivers> network;
	double computeMs = 0.0;
	RiverMap riverMap;
	bool stale = false;				//rivers have to be computed again
};
