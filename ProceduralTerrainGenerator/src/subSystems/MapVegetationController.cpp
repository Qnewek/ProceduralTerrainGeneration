#include "MapVegetationController.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <new>
#include <utility>

#include <GL/glew.h>

#include "RenderPanels.h"
#include "Sculpt.h"
#include "ViewportProjector.h"

MapVegetationController::~MapVegetationController()
{
	//The members (job among them) are destroyed after this; its future waits only until the placement sees the flag
	if (cancel) {
		*cancel = true;
	}
}

void MapVegetationController::SetModels(VegetationModels* _models)
{
	models = _models;
	if (!models) {
		vegetation.ClearExtraInstances();
		placedLayer.ClearExtraInstances();
	}
}

void MapVegetationController::ReloadShaders()
{
	vegetation.ReloadShader();
	placedLayer.ReloadShader();
}

void MapVegetationController::OnNewMap()
{
	vegetation.ClearExtraInstances();
	plantCount = 0;
	plantKept = vegexport::Kept::ALL;
	OnDependenciesChanged();
	stroke.reset();
	placedPlants = placedplants::Layer();
	placedLayer.ClearExtraInstances();
	placedUploadStale = true;
}

void MapVegetationController::OnMapShown(double pixelMetresX)
{
	//Plants in the true size of a pixel: it is drawn worldUnitsPerTexel wide
	vegetation.SetUnitsPerMetre(static_cast<float>(TerrainView::worldUnitsPerTexel / pixelMetresX));
	placedLayer.SetUnitsPerMetre(vegetation.GetUnitsPerMetre());
	OnDependenciesChanged();
	//The placed plants stand on the new heights
	placedUploadStale = true;
}

void MapVegetationController::OnDependenciesChanged()
{
	stale = true;
	version++;
	if (cancel) {
		*cancel = true;
	}
}

void MapVegetationController::SetPlaced(placedplants::Layer layer)
{
	placedPlants = std::move(layer);
	placedUploadStale = true;
}

void MapVegetationController::ScaleBrushRadius(float wheel)
{
	plantRadius = std::clamp(plantRadius * std::pow(1.1f, wheel), 0.5f, 500.0f);
}

int MapVegetationController::ReadyModels() const
{
	if (!models) {
		return 0;
	}
	int ready = 0;
	for (const VegetationModels::Model& m : models->GetModels()) {
		ready += m.state == VegetationModels::State::READY && !m.variants.empty() ? 1 : 0;
	}
	return ready;
}

std::vector<vegexport::Model> MapVegetationController::PlantModels() const
{
	return models ? models->ExportModels() : std::vector<vegexport::Model>{};
}

glm::vec2 MapVegetationController::PlantTexelZero(const TerrainView& view) const
{
	//As the water of the rivers
	return (-glm::vec2(view.GetMapWidth(), view.GetMapHeight()) * 0.5f + 0.5f) * TerrainView::worldUnitsPerTexel;
}

vegexport::Input MapVegetationController::PlantInput(double pixelMetresX, float metresPerUnit, std::optional<float> seaLevelMetres,
	const mapbiomes::Settings& biomeSettings, bool riversOn, const std::shared_ptr<const hydrology::MapRivers>& riverNetwork) const
{
	vegexport::Input input;
	for (const biome::Biome& b : biomeSettings.config.table) {
		input.plants.push_back(b.plants);
	}
	input.models = PlantModels();
	const float pixel = static_cast<float>(pixelMetresX);
	input.metresPerUnit = metresPerUnit;
	input.metresPerTexel = pixel;
	//The cells lie where the climate noises put the map, so a map sent from TerrainGen gets the trees TerrainGen has there
	input.mapTexel = glm::ivec2(glm::round(biomeSettings.climateOrigin));
	input.limit = vegexport::maxMapInstances;
	//Nothing stands in the sea; without one nothing is water
	input.settings.waterHeight = seaLevelMetres ? *seaLevelMetres / metresPerUnit : -FLT_MAX;
	//Elevation of the plants as the biomes of the map see it: (metres - base) / height unit over the water height of the biomes
	input.settings.elevationScale = metresPerUnit / biomeSettings.heightUnitMetres;
	input.settings.elevationOffset = -biomeSettings.baseMetres / biomeSettings.heightUnitMetres;
	input.settings.elevationWater = mapbiomes::WaterHeight(biomeSettings, seaLevelMetres);
	input.settings.density = settings.density;
	input.settings.seed = static_cast<uint32_t>(biomeSettings.config.detailSeed);
	input.lodRanges = vegetation.LodRanges();
	//Rivers and lakes: network positions are map texels, levels metres / mapMetresPerHeight
	if (riversOn && riverNetwork && riverNetwork->error.empty()) {
		//Shares the network (aliasing pointer): an 8192² map has a network of gigabytes
		input.rivers = std::shared_ptr<const hydrology::Network>(riverNetwork, &riverNetwork->network);
		input.settings.riverOrigin = glm::vec2(input.mapTexel);
		input.settings.riverPositionScale = 1.0f / pixel;
		input.settings.riverHeightScale = hydrology::mapMetresPerHeight / metresPerUnit;
	}
	return input;
}

void MapVegetationController::Update(const HeightField& map, double pixelMetresX, float metresPerUnit, std::optional<float> seaLevelMetres,
	uint64_t mapVersion, bool busy, bool biomesOn, bool biomesPending, const TextureClass* biomeIds, uint64_t biomeIdsVersion,
	const mapbiomes::Settings& biomeSettings, bool riversOn, bool riversCurrent,
	const std::shared_ptr<const hydrology::MapRivers>& riverNetwork, const TerrainView& view)
{
	//Another model set: the layers drop the old instances themselves, both sets are placed again with the new models
	if (models && models->ListVersion() != plantListVersion) {
		plantListVersion = models->ListVersion();
		const auto& list = models->GetModels();
		brushModels.erase(std::remove_if(brushModels.begin(), brushModels.end(), [&](const std::string& name) {
			return std::none_of(list.begin(), list.end(), [&](const VegetationModels::Model& m) { return m.name == name; });
		}), brushModels.end());
		OnDependenciesChanged();
		placedUploadStale = true;
	}
	if (std::optional<PlantResult> result = job.TryTake()) {
		cancel.reset();
		if (result->version != version || !On(biomesOn)) {
			//Placed (or failed) for an older state: dropped; stale is set then, a new one starts below
		}
		else if (!result->error.empty()) {
			vegetation.ClearExtraInstances();
			plantCount = 0;
			plantStatus = "Could not place the plants: " + result->error;
			plantStatusIsError = true;
		}
		else {
			//Started with this version, so with the current list (a new list changes the version)
			vegetation.SetExtraInstances(result->instances, plantListVersion);
			plantKept = result->kept;
			plantCount = result->count;
			plantMs = result->ms;
			plantStatus.clear();
			plantStatusIsError = false;
		}
	}
	const int ready = ReadyModels();
	//The plants put by hand, whatever the automatic ones do
	if (placedUploadStale || ready != placedUploadModels) {
		UploadPlacedPlants(map, pixelMetresX, metresPerUnit, view);
	}
	//Pixels below 1 cm get no plants (vegexport::minPlantPixelMetres): the Vegetation tab says so
	if (!On(biomesOn) || map.Empty() || ready == 0 || pixelMetresX < vegexport::minPlantPixelMetres) {
		if (vegetation.HasExtraInstances()) {
			vegetation.ClearExtraInstances();
		}
		plantCount = 0;
		plantKept = vegexport::Kept::ALL;
		//Placed again when they come back
		stale = true;
		return;
	}
	//Plants of the table (the biome editor does not report them as a change of the biomes) or models that finished loading
	const std::vector<biome::Biome>& table = biomeSettings.config.table;
	bool samePlants = placedTablePlants.size() == table.size() && ready == placedReadyModels;
	for (size_t i = 0; samePlants && i < table.size(); i++) {
		samePlants = placedTablePlants[i] == table[i].plants;
	}
	if (!samePlants && !stale) {
		OnDependenciesChanged();
	}

	//Only from a finished state: no stroke, biomes, land cover and rivers of this map computed
	if (!stale || job.IsRunning() || busy || biomesPending || !riversCurrent) {
		return;
	}
	const int width = map.GetWidth(), height = map.GetHeight();
	if (!biomeIds || biomeIds->GetWidth() != width || biomeIds->GetHeight() != height || biomeIdsVersion != mapVersion) {
		//The pass of the biomes for these heights has not run yet (or the climate failed); it marks the plants out of date when it does
		return;
	}
	stale = false;
	placedTablePlants.clear();
	for (const biome::Biome& b : table) {
		placedTablePlants.push_back(b.plants);
	}
	placedReadyModels = ready;

	try {
		BiomeMap ids(width, height);
		biomeIds->Read(GL_RED_INTEGER, GL_INT, static_cast<int>(ids.Size() * sizeof(int)), ids.Data());
		const glm::vec2 texelZero = PlantTexelZero(view);
		vegexport::Input input = PlantInput(pixelMetresX, metresPerUnit, seaLevelMetres, biomeSettings, riversOn, riverNetwork);
		cancel = std::make_shared<std::atomic<bool>>(false);
		input.cancel = cancel;
		job.Start([units = map, ids = std::move(ids), input = std::move(input), texelZero, plantVersion = version]() {
			PlantResult result;
			result.version = plantVersion;
			const auto start = std::chrono::steady_clock::now();
			//An exception would come back in future.get() on the main thread and end the app
			try {
				vegexport::Limited limited = vegexport::PlaceMapLimited(units, {}, ids, input);
				result.kept = limited.kept;
				result.count = limited.placed.size();
				result.instances = vegexport::ToAppInstances(limited.placed, texelZero, input.metresPerUnit, input.metresPerTexel);
				//In the order SetExtraInstances culls them by, so the frame taking the result skips sorting 2 million plants
				vegetation::SortIntoSquares(result.instances, VegetationLayer::ExtraSquare());
			}
			catch (const std::bad_alloc&) {
				result.instances.clear();
				result.error = "not enough memory";
			}
			catch (const std::exception& e) {
				result.instances.clear();
				result.error = e.what();
			}
			result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			return result;
		});
	}
	catch (const std::bad_alloc&) {
		plantStatus = "Could not place plants: not enough memory";
		plantStatusIsError = true;
	}
	catch (const std::exception& e) {
		plantStatus = std::string("Could not place plants: ") + e.what();
		plantStatusIsError = true;
	}
}

void MapVegetationController::UploadPlacedPlants(const HeightField& map, double pixelMetresX, float metresPerUnit, const TerrainView& view)
{
	placedUploadStale = false;
	placedUploadModels = ReadyModels();
	if (placedPlants.plants.empty() || map.Empty() || placedUploadModels == 0) {
		placedLayer.ClearExtraInstances();
		return;
	}
	const float pixel = static_cast<float>(pixelMetresX);
	const std::vector<vegexport::Placed> placed = placedplants::ToPlaced(placedPlants, map, metresPerUnit, pixel, PlantModels());
	placedLayer.SetExtraInstances(vegexport::ToAppInstances(placed, PlantTexelZero(view), metresPerUnit, pixel), models->ListVersion());
}

void MapVegetationController::UpdateBrush(bool pressed, bool held, bool invert, std::optional<glm::vec2> hoverTexel, bool brushOn,
	bool active, bool busy, const Camera& camera, const HeightField& map, double pixelMetresX, std::optional<float> seaLevelMetres,
	const std::function<void(mapedit::Step)>& pushHistory, const std::function<void()>& markDirty)
{
	const bool canPlace = brushOn && active && !map.Empty() && !camera.MouseControl();
	if (stroke) {
		//Let go, also outside the window or after losing the focus, or the brush turned off
		if (!held || !canPlace) {
			FinishBrushStroke(seaLevelMetres, pushHistory);
			return;
		}
	}
	else {
		if (!pressed || !canPlace || !hoverTexel || busy) {
			return;
		}
		PlantStroke started;
		started.erase = invert;
		if (started.erase && placedPlants.plants.empty()) {
			return;
		}
		if (!started.erase) {
			//Ticked models that are loaded now
			for (const vegexport::Model& m : PlantModels()) {
				if (m.variants > 0 && std::find(brushModels.begin(), brushModels.end(), m.name) != brushModels.end()) {
					started.brush.models.push_back(m.name);
					started.brush.variants.push_back(m.variants);
				}
			}
			if (started.brush.models.empty()) {
				plantBrushStatus = "Tick at least one loaded model of the brush";
				return;
			}
			started.brush.count = plantBrushCount;
			started.brush.radius = plantRadius;
			started.brush.spacing = plantSpacing;
			started.brush.scaleMin = std::min(plantScaleMin, plantScaleMax);
			started.brush.scaleMax = std::max(plantScaleMin, plantScaleMax);
		}
		plantBrushStatus.clear();
		started.before = placedPlants;
		stroke = std::move(started);
	}
	//Cursor over the sky or off the map: this frame places nothing
	if (!hoverTexel) {
		return;
	}
	PlantStroke& s = *stroke;
	const float pixel = static_cast<float>(pixelMetresX);
	const glm::vec2 at = *hoverTexel * pixel;
	const float step = std::max({ plantSpacing, plantRadius * 0.5f, pixel });
	if (s.dabbed && glm::distance(at, s.lastDab) < step) {
		return;
	}
	s.dabbed = true;
	s.lastDab = at;
	size_t changed = 0;
	if (s.erase) {
		changed = placedplants::Erase(placedPlants, at, plantRadius);
	}
	else {
		s.brush.centre = at;
		s.brush.seed = ++plantSeed;
		changed = placedplants::Scatter(placedPlants, s.brush, glm::vec2(map.GetWidth() - 1, map.GetHeight() - 1) * pixel);
	}
	if (changed > 0) {
		s.changed = true;
		placedUploadStale = true;
		markDirty();
	}
}

void MapVegetationController::FinishBrushStroke(std::optional<float> seaLevelMetres, const std::function<void(mapedit::Step)>& pushHistory)
{
	PlantStroke finished = std::move(*stroke);
	stroke.reset();
	if (!finished.changed) {
		return;
	}
	pushHistory({ finished.erase ? "Erase plants" : "Place plants", std::nullopt, seaLevelMetres, std::nullopt, std::move(finished.before) });
}

void MapVegetationController::Draw(Camera& camera, LightSource& light, const TerrainRenderSettings& renderSettings, const TerrainView& view,
	const HeightField& map, double pixelMetresX)
{
	vegetation.Draw(camera, light, renderSettings, models);
	//The plants put by hand are drawn with the settings of the "Drawing" node of the Vegetation tab
	placedLayer.CopyViewSettings(vegetation);
	placedLayer.Draw(camera, light, renderSettings, models);
	ProjectPlacedDots(camera, light, renderSettings, view, map, pixelMetresX);
	lastLight = &light;
}

void MapVegetationController::ProjectPlacedDots(Camera& camera, const LightSource& light, const TerrainRenderSettings& renderSettings,
	const TerrainView& view, const HeightField& map, double pixelMetresX)
{
	placedDots.clear();
	if (!renderSettings.map2d || placedPlants.plants.empty() || map.Empty()) {
		return;
	}
	const FrameUniforms::Block block = TerrainView::FrameBlock(camera, light, renderSettings, view.GetFlatViewMin(), view.GetFlatViewMax());
	const ViewportProjector projector(block.projection * block.view);
	const glm::ivec2 size(map.GetWidth(), map.GetHeight());
	const float pixel = static_cast<float>(pixelMetresX);
	//The view from above is orthographic, so the screen is a linear function of the texel: the texels on screen (plus one) bound the dots,
	//and the thinning to maxPlacedDots counts only those (a zoomed view keeps every dot it shows)
	auto ndcOf = [&](glm::vec2 texel) {
		return projector.Ndc(sculpt::TexelToWorld(texel, 0.0f, renderSettings.heightScale, renderSettings.modelScale, size));
	};
	const glm::vec2 ndc0 = ndcOf(glm::vec2(0.0f));
	const glm::mat2 toNdc(ndcOf(glm::vec2(1.0f, 0.0f)) - ndc0, ndcOf(glm::vec2(0.0f, 1.0f)) - ndc0);
	if (std::abs(glm::determinant(toNdc)) < 1e-12f) {
		return;
	}
	const glm::mat2 toTexel = glm::inverse(toNdc);
	glm::vec2 visibleMin(std::numeric_limits<float>::max()), visibleMax(std::numeric_limits<float>::lowest());
	for (const glm::vec2 corner : { glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f) }) {
		const glm::vec2 texel = toTexel * (corner - ndc0);
		visibleMin = glm::min(visibleMin, texel);
		visibleMax = glm::max(visibleMax, texel);
	}
	//Off a smaller map (kept, not drawn); a plant may stand up to half a texel before texel 0
	visibleMin = glm::max(visibleMin - 1.0f, glm::vec2(-1.0f));
	visibleMax = glm::min(visibleMax + 1.0f, glm::vec2(size - 1));
	auto visible = [&](glm::vec2 texel) {
		return texel.x >= visibleMin.x && texel.y >= visibleMin.y && texel.x <= visibleMax.x && texel.y <= visibleMax.y;
	};
	size_t onScreen = 0;
	for (const placedplants::Plant& plant : placedPlants.plants) {
		onScreen += visible(plant.position / pixel) ? 1 : 0;
	}
	if (onScreen == 0) {
		return;
	}
	const size_t stride = (onScreen + maxPlacedDots - 1) / maxPlacedDots;
	placedDots.reserve(onScreen / stride + 1);
	size_t seen = 0;
	for (const placedplants::Plant& plant : placedPlants.plants) {
		const glm::vec2 texel = plant.position / pixel;
		if (!visible(texel) || seen++ % stride != 0) {
			continue;
		}
		const glm::ivec2 nearest = glm::clamp(glm::ivec2(glm::round(texel)), glm::ivec2(0), size - 1);
		const glm::vec3 world = sculpt::TexelToWorld(texel, map.At(nearest.x, nearest.y), renderSettings.heightScale, renderSettings.modelScale, size);
		if (const std::optional<ImVec2> point = projector.Project(world)) {
			placedDots.push_back(*point);
		}
	}
	dotsClipMin = projector.ClipMin();
	dotsClipMax = projector.ClipMax();
}

void MapVegetationController::DrawPlacedDotsImGui(bool flatView) const
{
	if (!placedDots.empty() && flatView) {
		ImDrawList* drawList = ImGui::GetBackgroundDrawList();
		drawList->PushClipRect(dotsClipMin, dotsClipMax, true);
		for (const ImVec2& dot : placedDots) {
			drawList->AddCircleFilled(dot, 3.0f, IM_COL32(0, 0, 0, 160), 8);
			drawList->AddCircleFilled(dot, 2.0f, IM_COL32(90, 220, 90, 255), 8);
		}
		drawList->PopClipRect();
	}
}

void MapVegetationController::ImGuiDraw(const HeightField& map, double pixelMetresX, bool biomesOn, bool busy, bool& plantBrushOn,
	std::optional<float> seaLevelMetres, const std::function<void()>& onPlantBrushActivated,
	const std::function<void(mapedit::Step)>& pushHistory, const std::function<void()>& markDirty)
{
	if (map.Empty()) {
		ImGui::TextDisabled("Load a map first (Load tab).");
		return;
	}
	PlantsImGui(map, pixelMetresX, biomesOn, markDirty);

	ImGui::SeparatorText("Plant brush");
	if (ImGui::Checkbox("Place plants with the mouse", &plantBrushOn) && plantBrushOn) {
		onPlantBrushActivated();
	}
	ImGui::SetItemTooltip("Left button puts the ticked models on the terrain: one at the cursor, or several spread over the circle");
	if (plantBrushOn) {
		if (ReadyModels() == 0) {
			ImGui::TextDisabled("No vegetation models loaded (python tools/fetch_models.py).");
		}
		else {
			ImGui::TextUnformatted("Models of the brush");
			const float rows = std::min(8.0f, static_cast<float>(ReadyModels()));
			if (ImGui::BeginChild("brushModels", ImVec2(0.0f, rows * ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y * 2.0f),
				ImGuiChildFlags_Borders)) {
				for (const vegexport::Model& m : PlantModels()) {
					if (m.variants == 0) {
						continue;
					}
					const auto found = std::find(brushModels.begin(), brushModels.end(), m.name);
					bool on = found != brushModels.end();
					if (ImGui::Checkbox(m.name.c_str(), &on)) {
						if (on) {
							brushModels.push_back(m.name);
						}
						else {
							brushModels.erase(found);
						}
					}
					ImGui::SameLine();
					ImGui::TextDisabled("(%s)", m.kind.c_str());
				}
			}
			ImGui::EndChild();
		}
		ImGui::SliderInt("Count##plantBrush", &plantBrushCount, 1, 50, "%d", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("1 = one plant exactly at the cursor; more = that many tries spread over the circle, each dab");
		ImGui::SliderFloat("Radius (m)##plantBrush", &plantRadius, 0.5f, 500.0f, "%.1f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
		ImGui::SliderFloat("Spacing (m)##plantBrush", &plantSpacing, 0.0f, 50.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("No plant closer than this to another placed plant");
		ImGui::DragFloatRange2("Scale##plantBrush", &plantScaleMin, &plantScaleMax, 0.01f, 0.25f, 4.0f, "%.2f", "%.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Size of each plant, chosen between these, times the size of the model");
		ImGui::TextDisabled("Left button: place, Ctrl: erase, Shift + wheel: radius");
		if (!plantBrushStatus.empty()) {
			ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "%s", plantBrushStatus.c_str());
		}
	}
	ImGui::BeginDisabled(busy || placedPlants.plants.empty());
	if (ImGui::Button("Clear placed plants")) {
		pushHistory({ "Clear placed plants", std::nullopt, seaLevelMetres, std::nullopt, std::move(placedPlants) });
		placedPlants = placedplants::Layer();
		placedUploadStale = true;
		markDirty();
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Removes every plant put by hand (Undo brings them back)");
	ImGui::SameLine();
	ImGui::TextDisabled("Placed by hand: %zu", placedPlants.plants.size());

	//Both layers draw with these (placedLayer copies them every frame); the statistics are of the automatic plants
	if (ImGui::TreeNode("Drawing##plants")) {
		RenderPanels::VegetationViewSettings(vegetation);
		ImGui::TreePop();
	}

	ImGui::SeparatorText("Models");
	if (models && lastLight) {
		RenderPanels::VegetationModelList(*models, *lastLight);
	}
	else {
		ImGui::TextDisabled("No vegetation models.");
	}
}

void MapVegetationController::PlantsImGui(const HeightField& map, double pixelMetresX, bool biomesOn, const std::function<void()>& markDirty)
{
	ImGui::SeparatorText("Automatic plants");
	if (ImGui::Checkbox("Plants", &settings.enabled)) {
		markDirty();
		OnDependenciesChanged();
	}
	ImGui::SetItemTooltip("Trees, shrubs and rocks of the biomes (their plants in the biome editor), in the true size of the map pixel");
	if (!settings.enabled) {
		return;
	}
	if (!biomesOn) {
		ImGui::TextDisabled("They grow from the biomes: turn on Biomes in the Biomes tab.");
		return;
	}
	if (ImGui::SliderFloat("Density##plants", &settings.density, 0.0f, mapproject::maxVegetationDensity, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
		markDirty();
	}
	//Placed again when the slider is let go, not for every value on the way
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		OnDependenciesChanged();
	}
	ImGui::SetItemTooltip("Multiplies the chance of every species; at most %.0f million plants (above that only trees, then none)",
		static_cast<double>(vegexport::maxMapInstances) / 1e6);
	if (ReadyModels() == 0) {
		ImGui::TextDisabled("No vegetation models loaded (python tools/fetch_models.py).");
		return;
	}
	if (!map.Empty() && pixelMetresX < vegexport::minPlantPixelMetres) {
		ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "No automatic plants: pixels below 1 cm");
		return;
	}
	if (!plantStatus.empty()) {
		ImGui::TextColored(plantStatusIsError ? ImVec4(1.0f, 0.3f, 0.3f, 1.0f) : ImVec4(0.6f, 0.9f, 0.6f, 1.0f), "%s", plantStatus.c_str());
	}
	if (job.IsRunning() || stale) {
		ImGui::TextDisabled("Placing plants...");
	}
	else if (plantKept == vegexport::Kept::NONE) {
		ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "Over 2 million trees: no plants. Crop the map or lower the density.");
	}
	else {
		ImGui::TextDisabled("Plants: %zu (%.1f s)", plantCount, plantMs / 1000.0);
		if (plantKept == vegexport::Kept::TREES_ONLY) {
			ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "Over 2 million plants: trees only");
		}
	}
}

void MapVegetationController::FillExport(ExportPanel::Pack& pack, const HeightField& map, double pixelMetresX, float metresPerUnit,
	std::optional<float> seaLevelMetres, bool biomesOn, bool biomesReady, const TextureClass* biomeIds,
	const mapbiomes::Settings& biomeSettings, bool riversOn, bool riversCurrent,
	const std::shared_ptr<const hydrology::MapRivers>& riverNetwork) const
{
	//Plants as shown: the automatic ones with the same input and limit, the ids of the same pass, slopes from the heights; then the placed ones
	const bool automatic = On(biomesOn);
	const bool hasPlaced = !placedPlants.plants.empty();
	if (ReadyModels() == 0) {
		pack.vegetationMissing = "Vegetation: no models loaded.";
	}
	else if (!automatic && !hasPlaced) {
		pack.vegetationMissing = "Vegetation: turn on Plants or place plants in the Vegetation tab.";
	}
	else if (automatic && !biomesReady) {
		pack.vegetationMissing = "Vegetation: wait until the biomes are computed.";
	}
	else if (automatic && !riversCurrent) {
		//The plants keep out of the water of the network, which belongs to the previous map until the new one comes
		pack.vegetationMissing = "Vegetation: wait until the rivers are computed.";
	}
	else if (automatic && !hasPlaced && plantKept == vegexport::Kept::NONE && !stale && !job.IsRunning()) {
		pack.vegetationMissing = "Vegetation: over 2 million trees on this map.";
	}
	else {
		const TextureClass* ids = automatic ? biomeIds : nullptr;
		pack.vegetation = ExportPanel::VegetationSource{ [this, automatic, &map, pixelMetresX, metresPerUnit, seaLevelMetres, &biomeSettings,
			riversOn, riverNetwork] {
			vegexport::Input input = PlantInput(pixelMetresX, metresPerUnit, seaLevelMetres, biomeSettings, riversOn, riverNetwork);
			if (!automatic) {
				input.layerMask = 0;
			}
			input.extra = placedplants::ToPlaced(placedPlants, map, metresPerUnit, static_cast<float>(pixelMetresX), input.models);
			return input;
		}, [] { return std::vector<glm::vec4>(); }, [&map, ids] {
			//Without automatic plants no ids are read: zeros of the map size place nothing (layer mask 0)
			if (!ids) {
				return BiomeMap(map.GetWidth(), map.GetHeight());
			}
			BiomeMap read(ids->GetWidth(), ids->GetHeight());
			ids->Read(GL_RED_INTEGER, GL_INT, static_cast<int>(read.Size() * sizeof(int)), read.Data());
			return read;
		} };
	}
}
