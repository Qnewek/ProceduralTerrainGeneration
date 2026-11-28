#include "RenderPanels.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "imgui.h"
#include "glm/gtc/type_ptr.hpp"

#include "Camera.h"
#include "ChunkWorld.h"
#include "GrassLayer.h"
#include "LightSource.h"
#include "NoisePreview.h"
#include "ShadowMap.h"
#include "VegetationLayer.h"
#include "WaterSurface.h"

void RenderPanels::ChunkWorldSettings(ChunkWorld& chunks)
{
	ImGui::SliderFloat("Detail distance", &chunks.lodDistance, 1.5f, 6.0f, "%.1f chunks");
	ImGui::SetItemTooltip("A chunk nearer to the camera than this many of its sizes is drawn as four chunks with twice the detail");
}

void RenderPanels::ChunkWorldUpdateTimes(const ChunkWorld& chunks)
{
	if (chunks.measuredChanges == 0 && !chunks.measuringChange) {
		return;
	}
	if (chunks.updateMs < 0.0) {
		ImGui::Text("Last change: waiting for the view...");
	}
	else if (chunks.fullDetailMs < 0.0) {
		ImGui::Text("Last change: in view after %.0f ms, waiting for full detail...", chunks.updateMs);
	}
	else {
		ImGui::Text("Last change: in view after %.0f ms, full detail after %.0f ms", chunks.updateMs, chunks.fullDetailMs);
	}
	ImGui::SetItemTooltip("Measured from the parameter change to the frame whose plan found every drawn chunk current,\n"
		"then until no chunk in view waits for generation. Includes waiting for frames (vsync)");
}

void RenderPanels::GrassSettings(GrassLayer& grass)
{
	ImGui::SeparatorText("Grass");
	ImGui::Checkbox("Grass", &grass.enabled);
	ImGui::SetItemTooltip("Blades of grass near the camera, on materials with grass (terrain_materials.json); needs biomes");
	if (!grass.enabled) {
		return;
	}
	ImGui::SliderFloat("Blades per m2", &grass.density, 1.0f, 32.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
	ImGui::SliderFloat("Grass range", &grass.range, 10.0f, 200.0f, "%.0f m", ImGuiSliderFlags_Logarithmic);
	ImGui::SetItemTooltip("Beyond a quarter of it the blades get sparser and wider; at its end they shrink away");
	ImGui::SliderFloat("Blade height", &grass.bladeHeight, 0.1f, 1.5f, "%.2f m");
	ImGui::SliderFloat("Blade width", &grass.bladeWidth, 0.01f, 0.2f, "%.3f m");
	ImGui::SliderFloat("Wind", &grass.windStrength, 0.0f, 1.0f, "%.2f");
	ImGui::SliderFloat("Wind speed", &grass.windSpeed, 0.0f, 5.0f, "%.1f");
	ImGui::SliderFloat("Wind direction", &grass.windAngle, 0.0f, 360.0f, "%.0f deg");
	ImGui::Text("Blades drawn: %d%s", grass.drawnBlades, static_cast<GLuint>(grass.drawnBlades) >= grass.capacity ? " (buffer full)" : "");
}

void RenderPanels::NoisePreviewImage(const NoisePreview& preview)
{
	if (!preview.colors) {
		return;
	}
	//As wide as the panel, but not taller than maxDrawHeight, so the noise settings below stay in view
	const float aspect = static_cast<float>(preview.colors->GetHeight()) / preview.colors->GetWidth();
	const float width = std::min(ImGui::GetContentRegionAvail().x, NoisePreview::maxDrawHeight / aspect);
	const float height = width * aspect;
	ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(preview.colors->GetID())), ImVec2(width, height));
	ImGui::TextDisabled("black = -1, gray = 0, white = 1");
}

void RenderPanels::ShadowSettings(ShadowMap& shadows)
{
	ImGui::SeparatorText("Shadows");
	ImGui::Checkbox("Sun shadows", &shadows.enabled);
	ImGui::SetItemTooltip("Shadows of the terrain and the plants in the 3D view of infinite generation");
	if (!shadows.enabled) {
		return;
	}
	ImGui::SliderFloat("Shadow distance", &shadows.distanceMetres, 50.0f, 2000.0f, "%.0f m", ImGuiSliderFlags_Logarithmic);
	ImGui::SetItemTooltip("Shadows fade out at this distance; a shorter one makes them sharper");
	ImGui::SliderInt("Cascades", &shadows.cascadeCount, 1, FrameUniforms::maxShadowCascades);
	ImGui::SetItemTooltip("Shadow maps of growing size from the camera on: more cascades = sharper nearDepth shadows, more drawing");
	static const int resolutions[] = { 1024, 2048, 4096 };
	static const char* resolutionNames[] = { "1024", "2048", "4096" };
	int current = 0;
	for (int i = 0; i < 3; i++) {
		if (resolutions[i] == shadows.resolution) {
			current = i;
		}
	}
	if (ImGui::Combo("Shadow resolution", &current, resolutionNames, 3)) {
		shadows.resolution = resolutions[current];
	}
	ImGui::Checkbox("Farthest cascade every other frame", &shadows.farEveryOther);
	ImGui::SetItemTooltip("The last cascade is drawn every other frame and reused in between (with 2 or more cascades): cheaper, its shadows may lag a frame");
	ImGui::SliderFloat("Shadow strength", &shadows.strength, 0.0f, 1.0f, "%.2f");
	ImGui::SetItemTooltip("Share of the sunlight a shadow takes away (the sky light stays)");
	ImGui::SliderFloat("Cascade split", &shadows.splitLambda, 0.0f, 1.0f, "%.2f");
	ImGui::SetItemTooltip("0 = cascades of equal depth, 1 = each cascade a fixed multiple of the one before (sharper close up)");
}

void RenderPanels::WaterSettings(WaterSurface& water)
{
	ImGui::SeparatorText("Water");
	ImGui::Checkbox("Water surface", &water.enabled);
	ImGui::SetItemTooltip("Sea surface at the water level of the terrain (3D and 2D map)");
	if (!water.enabled) {
		return;
	}
	ImGui::Checkbox("Reflections", &water.reflections);
	ImGui::SetItemTooltip("Terrain and plants reflected in the water, traced through the image on screen;\n"
		"what is off screen reflects the sky instead");
	ImGui::SliderFloat("Clarity", &water.clarity, 0.5f, 20.0f, "%.1f m", ImGuiSliderFlags_Logarithmic);
	ImGui::SetItemTooltip("Water along the view through which about a third of the ground under it still shows");
	ImGui::SliderFloat("Waves", &water.waveStrength, 0.0f, 3.0f, "%.2f");
	ImGui::SliderFloat("Refraction", &water.refraction, 0.0f, 3.0f, "%.2f");
	ImGui::SetItemTooltip("How much the waves shift the ground seen under the water");
	ImGui::ColorEdit3("Shallow water", &water.shallowColor.x);
	ImGui::ColorEdit3("Deep water", &water.deepColor.x);
}

void RenderPanels::VegetationSettings(VegetationLayer& vegetation)
{
	ImGui::Checkbox("Show in the infinite world", &vegetation.enabled);
	ImGui::SetItemTooltip("Trees, shrubs and rocks on the ground near the camera, trees also far away; needs biomes (species are picked per biome)");
	ImGui::SliderFloat("Density", &vegetation.density, 0.0f, 3.0f);
	ImGui::SetItemTooltip("Multiplies the chance of every species; a change places everything again");
	ImGui::Checkbox("Plant shadows", &vegetation.shadows);
	ImGui::SetItemTooltip("Plants cast sun shadows (Display > Shadows); every cascade draws them again");
	VegetationViewSettings(vegetation);
	ImGui::Text("Placed: %zu on %zu chunks (last placement %.2f ms)", vegetation.PlacedCount(), vegetation.placed.size(), vegetation.placementMs);
}

void RenderPanels::VegetationViewSettings(VegetationLayer& vegetation)
{
	auto& ranges = vegetation.ranges;
	ImGui::SliderFloat("Detail distance", &vegetation.detailScale, 0.25f, 5.0f, "%.2fx", ImGuiSliderFlags_Logarithmic);
	ImGui::SetItemTooltip("Multiplies the distances below (LOD 1, LOD 2, impostors) of all layers; trees get full models up to %.0f m.\n"
		"Full tree models have about 150k triangles each, so larger values cost GPU time quickly", ranges[0].lod1 * vegetation.detailScale);
	ImGui::Checkbox("Impostors", &vegetation.impostors);
	ImGui::SetItemTooltip("Distant trees as camera-facing pictures baked from 64 directions; off = LOD 2 meshes up to the range");
	if (ImGui::TreeNode("Distances (m)")) {
		for (int l = 0; l < vegetation::layerCount; l++) {
			ImGui::PushID(l);
			ImGui::TextUnformatted(vegetation::layerNames[l]);
			VegetationLayer::LayerRange& r = ranges[l];
			ImGui::DragFloat("LOD 1 from", &r.lod1, 1.0f, 1.0f, r.lod2);
			ImGui::DragFloat("LOD 2 from", &r.lod2, 1.0f, r.lod1, r.impostor);
			ImGui::DragFloat("Impostors from", &r.impostor, 1.0f, r.lod2, r.max);
			ImGui::SetItemTooltip("Only models with impostors (trees); others keep LOD 2 up to the range");
			ImGui::DragFloat("Range", &r.max, 2.0f, r.impostor, 10000.0f);
			if (l == static_cast<int>(vegetation::Layer::TREES)) {
				ImGui::SetItemTooltip("Beyond the chunks of full detail trees stand on coarser chunks; the render distance limits it too");
			}
			ImGui::PopID();
		}
		ImGui::TreePop();
	}
	const auto& perLod = vegetation.drawnPerLod;
	ImGui::Text("Drawn: %d (LOD 0/1/2: %d / %d / %d, impostors %d)", vegetation.drawnInstances, perLod[0], perLod[1], perLod[2],
		perLod[VegetationLayer::impostorLod]);
	ImGui::Text("Triangles: %.2f M", static_cast<double>(vegetation.drawnTriangles) / 1e6);
}

void RenderPanels::CameraSettings(Camera& camera)
{
	ImGui::DragFloat3("Position", glm::value_ptr(camera.position), 1.0f);
	//World units per second; a map texel is 4 units at model scale 1
	ImGui::SliderFloat("Speed", &camera.initSpeed, 0.1f, 2000.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
	ImGui::SliderFloat("FOV", &camera.fov, 1.0f, 120.0f);
	ImGui::SliderFloat("Sensitivity", &camera.sensitivity, 0.01f, 1.0f);
	//Chunks of the infinite world get coarser with distance, so they can be seen far away
	ImGui::SliderFloat("Render distance", &camera.viewDist.y, 500.0f, 50000.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
	ImGui::TextDisabled("WASD, Space/Left Shift to move, M = mouse look, Esc = release the mouse");
}

void RenderPanels::CameraOutput(const Camera& camera)
{
	ImGui::Text("Press 'm' to enable rotation of the camera using mouse, press 'ESC' to exit mouse control");
	ImGui::Text("Press 'w', 'a', 's', 'd' to move camera, 'space' to move up, 'left shift' to move down");
	ImGui::Text("Camera Position: (%.2f, %.2f, %.2f)", camera.position.x, camera.position.y, camera.position.z);
}

void RenderPanels::LightSettings(LightSource& light)
{
	ImGui::SliderFloat("Sun azimuth", &light.azimuth, 0.0f, 360.0f, "%.0f deg");
	//Shown as a clock; the sun goes over the zenith at noon and under the ground at night
	float hours = light.GetTimeOfDay();
	const int minutes = static_cast<int>(hours * 60.0f + 0.5f) % (24 * 60);
	char clock[8];
	std::snprintf(clock, sizeof(clock), "%02d:%02d", minutes / 60, minutes % 60);
	if (ImGui::SliderFloat("Time of day", &hours, 0.0f, 24.0f, clock)) {
		light.SetElevation((hours - 6.0f) * 15.0f);
	}
	ImGui::Checkbox("Day cycle", &light.dayCycle);
	if (light.dayCycle) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		ImGui::SliderFloat("Day length", &light.dayMinutes, 1.0f, 60.0f, "%.0f min");
	}
	//Both are tinted by the light of the sky (sky.glsl): the sunlight by the air it passes, the ambient by the whole sky
	ImGui::ColorEdit3("Ambient", &light.ambient.x);
	ImGui::ColorEdit3("Sunlight", &light.diffuse.x);
	ImGui::Checkbox("Moon", &light.moon);
	ImGui::SetItemTooltip("A full moon opposite the sun lights the night: direction, shadows and glints like the sun");
	if (light.moon) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		ImGui::SliderFloat("Moon brightness", &light.moonBrightness, 0.0f, 2.0f, "%.2f");
	}
	ImGui::Checkbox("Lighting", &light.lightOn);
	ImGui::SameLine();
	ImGui::Checkbox("Fog", &light.fog);
	if (light.fog) {
		ImGui::SliderFloat("Haze visibility", &light.hazeVisibility, 0.0f, 100.0f, light.hazeVisibility > 0.0f ? "%.1f km" : "no haze");
		ImGui::SliderFloat("Haze height", &light.hazeHeight, 10.0f, 2000.0f, "%.0f m", ImGuiSliderFlags_Logarithmic);
		//Stored as a share, shown in percent of the camera render distance
		float percent = light.fogStart * 100.0f;
		if (ImGui::SliderFloat("Fog start", &percent, 0.0f, 99.0f, "%.0f%% of render distance")) {
			light.fogStart = percent / 100.0f;
		}
	}
	ImGui::SeparatorText("Clouds");
	ImGui::Checkbox("Clouds", &light.clouds);
	if (light.clouds) {
		ImGui::SliderFloat("Coverage", &light.cloudCoverage, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Cloud density", &light.cloudDensity, 0.1f, 3.0f, "%.2f");
		//Above the highest terrain (TerrainGen: 256 m), which Clouds relies on while the camera is below the clouds
		ImGui::SliderFloat("Cloud base", &light.cloudBase, 400.0f, 4000.0f, "%.0f m");
		ImGui::SliderFloat("Cloud thickness", &light.cloudThickness, 100.0f, 3000.0f, "%.0f m");
		ImGui::SliderFloat("Cloud shadows", &light.cloudShadows, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Wind speed", &light.windSpeed, 0.0f, 100.0f, "%.0f m/s");
		ImGui::SliderFloat("Wind direction", &light.windAzimuth, 0.0f, 360.0f, "%.0f deg");
		ImGui::Checkbox("Temporal smoothing", &light.cloudSmoothing);
		ImGui::SetItemTooltip("Blends every frame of the clouds into the frames before: no grain, a short trail when they change fast");
	}
}
