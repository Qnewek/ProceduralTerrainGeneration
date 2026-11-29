#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "glm/glm.hpp"
#include "imgui.h"

#include "BiomeConfig.h"
#include "Camera.h"
#include "ExportPanel.h"
#include "GenerationJob.h"
#include "Grid.h"
#include "Hydrology.h"
#include "LightSource.h"
#include "MapBiomes.h"
#include "MapEdit.h"
#include "MapProject.h"
#include "PlacedPlants.h"
#include "TerrainView.h"
#include "TextureClass.h"
#include "VegetationExport.h"
#include "VegetationLayer.h"
#include "VegetationModels.h"

//Plants of the working copy ("Imported map" mode): automatic biome plants placed in the background (stage D4)
//and hand-placed plants from the plant brush, plus the Vegetation tab UI
class MapVegetationController
{
public:
	MapVegetationController() = default;
	//Stops a running placement of plants early, so closing the app does not wait for all of it
	~MapVegetationController();
	MapVegetationController(const MapVegetationController&) = delete;
	MapVegetationController& operator=(const MapVegetationController&) = delete;

	void SetModels(VegetationModels* _models);
	void ReloadShaders();
	void OnNewMap();
	void OnMapShown(double pixelMetresX);
	void OnDependenciesChanged();
	void MarkPlacedUploadStale() { placedUploadStale = true; }

	bool On(bool biomesOn) const { return biomesOn && settings.enabled; }
	bool StrokeActive() const { return stroke.has_value(); }
	int ReadyModels() const;

	const mapproject::VegetationSettings& Settings() const { return settings; }
	void SetSettings(const mapproject::VegetationSettings& _settings) { settings = _settings; }
	const placedplants::Layer& Placed() const { return placedPlants; }
	placedplants::Layer& PlacedMutable() { return placedPlants; }
	void SetPlaced(placedplants::Layer layer);

	float BrushRadiusTexels(double pixelMetresX) const { return plantRadius / static_cast<float>(pixelMetresX); }
	void ScaleBrushRadius(float wheel);

	//Takes a finished placement, starts a new one when the plants are out of date; called every frame (GL thread)
	void Update(const HeightField& map, double pixelMetresX, float metresPerUnit, std::optional<float> seaLevelMetres, uint64_t mapVersion,
		bool busy, bool biomesOn, bool biomesPending, const TextureClass* biomeIds, uint64_t biomeIdsVersion,
		const mapbiomes::Settings& biomeSettings, bool riversOn, bool riversCurrent,
		const std::shared_ptr<const hydrology::MapRivers>& riverNetwork, const TerrainView& view);

	//Starts, continues or ends a stroke of the plant brush (GL thread)
	void UpdateBrush(bool pressed, bool held, bool invert, std::optional<glm::vec2> hoverTexel, bool brushOn, bool active, bool busy,
		const Camera& camera, const HeightField& map, double pixelMetresX, std::optional<float> seaLevelMetres,
		const std::function<void(mapedit::Step)>& pushHistory, const std::function<void()>& markDirty);

	void Draw(Camera& camera, LightSource& light, const TerrainRenderSettings& renderSettings, const TerrainView& view,
		const HeightField& map, double pixelMetresX);
	void DrawPlacedDotsImGui(bool flatView) const;

	void ImGuiDraw(const HeightField& map, double pixelMetresX, bool biomesOn, bool busy, bool& plantBrushOn,
		std::optional<float> seaLevelMetres, const std::function<void()>& onPlantBrushActivated,
		const std::function<void(mapedit::Step)>& pushHistory, const std::function<void()>& markDirty);

	void FillExport(ExportPanel::Pack& pack, const HeightField& map, double pixelMetresX, float metresPerUnit,
		std::optional<float> seaLevelMetres, bool biomesOn, bool biomesReady, const TextureClass* biomeIds,
		const mapbiomes::Settings& biomeSettings, bool riversOn, bool riversCurrent,
		const std::shared_ptr<const hydrology::MapRivers>& riverNetwork) const;

private:
	struct PlantResult {
		std::vector<vegetation::Instance> instances;
		vegexport::Kept kept = vegexport::Kept::ALL;
		size_t count = 0;
		uint64_t version = 0;	//plantVersion when it started
		double ms = 0.0;
		std::string error;		//out of memory; instances empty
	};

	struct PlantStroke {
		placedplants::Layer before;
		placedplants::Brush brush;				//models, count, spacing and scale of the stroke; centre and seed set per dab
		glm::vec2 lastDab = glm::vec2(0.0f);	//metres
		bool dabbed = false;
		bool changed = false;
		bool erase = false;
	};

	//Every model of the list with its loaded variants (0 = not loaded), as placement and export name them
	std::vector<vegexport::Model> PlantModels() const;
	//World XZ (before modelScale) of the centre of texel (0, 0), where the plants of map metre (0, 0) are drawn
	glm::vec2 PlantTexelZero(const TerrainView& view) const;
	//What placement needs, for the plants shown and for the export (the same plants)
	vegexport::Input PlantInput(double pixelMetresX, float metresPerUnit, std::optional<float> seaLevelMetres,
		const mapbiomes::Settings& biomeSettings, bool riversOn, const std::shared_ptr<const hydrology::MapRivers>& riverNetwork) const;

	void UploadPlacedPlants(const HeightField& map, double pixelMetresX, float metresPerUnit, const TerrainView& view);
	void FinishBrushStroke(std::optional<float> seaLevelMetres, const std::function<void(mapedit::Step)>& pushHistory);
	void ProjectPlacedDots(Camera& camera, const LightSource& light, const TerrainRenderSettings& renderSettings,
		const TerrainView& view, const HeightField& map, double pixelMetresX);
	void PlantsImGui(const HeightField& map, double pixelMetresX, bool biomesOn, const std::function<void()>& markDirty);

	VegetationModels* models = nullptr;
	VegetationLayer vegetation;
	mapproject::VegetationSettings settings;
	GenerationJob<PlantResult> job;
	bool stale = false;
	uint64_t version = 0;							//grows with every change; a placement started with an older one is dropped
	std::shared_ptr<std::atomic<bool>> cancel;		//of the running placement; set by a change so it stops early
	//Plants of the biome table and ready models the last placement started with; a change places again
	std::vector<std::vector<biome::Plant>> placedTablePlants;
	int placedReadyModels = -1;
	uint64_t plantListVersion = 0;					//VegetationModels::ListVersion both sets were placed with
	vegexport::Kept plantKept = vegexport::Kept::ALL;
	size_t plantCount = 0;
	double plantMs = 0.0;
	std::string plantStatus;
	bool plantStatusIsError = false;

	//Plants put by hand: their own layer, in the history and the project, never placed again by a biome change
	placedplants::Layer placedPlants;
	VegetationLayer placedLayer;
	bool placedUploadStale = true;
	int placedUploadModels = -1;		//ready models of the last upload; more loaded = upload again
	std::optional<PlantStroke> stroke;
	std::vector<std::string> brushModels;	//names of the models the brush picks from
	float plantRadius = 10.0f;				//metres
	int plantBrushCount = 1;
	float plantSpacing = 2.0f;				//metres
	float plantScaleMin = 0.8f, plantScaleMax = 1.2f;
	uint32_t plantSeed = 0;
	const LightSource* lastLight = nullptr;	//of the last Draw, for the model preview of the Vegetation tab
	std::string plantBrushStatus;			//why the brush placed nothing

	//The 2D map draws no plants: the placed ones are shown as dots, projected after each Draw (window points) and drawn by ImGui
	std::vector<ImVec2> placedDots;
	ImVec2 dotsClipMin{}, dotsClipMax{};
	static constexpr size_t maxPlacedDots = 50000;	//above it every n-th plant
};
