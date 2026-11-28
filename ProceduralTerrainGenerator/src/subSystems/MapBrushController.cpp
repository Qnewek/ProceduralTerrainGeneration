#include "MapBrushController.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <new>
#include <numbers>
#include <utility>

#include <GL/glew.h>

#include "ViewportProjector.h"

namespace {
	//Points of the brush outline
	constexpr int outlinePoints = 48;
	constexpr float largestRadius = 512.0f;
	//Longest frame a dab is scaled by: after a stall the brush does not jump by a large step
	constexpr float longestFrame = 0.1f;

	bool TowardsTarget(sculpt::Brush brush)
	{
		return brush == sculpt::Brush::SMOOTH || brush == sculpt::Brush::FLATTEN;
	}
}

static_assert(sculpt::worldUnitsPerTexel == TerrainView::worldUnitsPerTexel, "sculpt picking assumes the texel size of TerrainView");

bool MapBrushController::Initialize()
{
	if (!sculptor.Initialize()) {
		std::cout << "[ERROR] MapImportSys: the sculpt shader could not be built\n";
		return false;
	}
	return true;
}

void MapBrushController::Reset()
{
	stroke.reset();
	hoverTexel.reset();
	depthRead.Cancel();
	lastPick.reset();
	brushOutline.clear();
}

bool MapBrushController::TakePress()
{
	return std::exchange(paintPressed, false);
}

bool MapBrushController::TakeCancel()
{
	return std::exchange(strokeCancelPressed, false);
}

ImU32 MapBrushController::SculptOutlineColor() const
{
	switch (brush.brush) {
	case sculpt::Brush::RAISE: return IM_COL32(255, 210, 80, 230);
	case sculpt::Brush::LOWER: return IM_COL32(90, 170, 255, 230);
	case sculpt::Brush::SMOOTH: return IM_COL32(140, 255, 140, 230);
	case sculpt::Brush::FLATTEN: return IM_COL32(255, 255, 255, 230);
	case sculpt::Brush::NOISE: return IM_COL32(230, 120, 255, 230);
	}
	return IM_COL32(255, 255, 255, 230);
}

float MapBrushController::CaptureInput(bool brushOn)
{
	const ImGuiIO& io = ImGui::GetIO();
	//Kept for Update, which runs before the next ImGui frame. Alt + left button is left to the camera
	paintHeld = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	//Not while the right or middle button drives the editor camera
	const bool cameraDrag = ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle);
	paintPressed = paintPressed || (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.WantCaptureMouse && !io.KeyAlt && !cameraDrag);
	strokeCancelPressed = strokeCancelPressed || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	paintInvert = io.KeyCtrl;
	if (!brushOn || io.WantCaptureMouse || !io.KeyShift || io.MouseWheel == 0.0f) {
		return 0.0f;
	}
	if (activeBrush == ActiveBrush::SCULPT) {
		brush.radius = std::clamp(brush.radius * std::pow(1.1f, io.MouseWheel), 1.0f, largestRadius);
		return 0.0f;
	}
	return io.MouseWheel;
}

void MapBrushController::DrawOutline(bool brushOn, ImU32 outlineColor) const
{
	if (!brushOn || brushOutline.size() < 2) {
		return;
	}
	//The background list draws over the 3D scene and under the panels
	ImDrawList* drawList = ImGui::GetBackgroundDrawList();
	drawList->PushClipRect(outlineClipMin, outlineClipMax, true);
	drawList->AddPolyline(brushOutline.data(), static_cast<int>(brushOutline.size()), IM_COL32(0, 0, 0, 140), ImDrawFlags_Closed, 3.5f);
	drawList->AddPolyline(brushOutline.data(), static_cast<int>(brushOutline.size()), outlineColor, ImDrawFlags_Closed, 1.5f);
	drawList->PopClipRect();
}

void MapBrushController::PickUnderCursor(Camera& camera, LightSource& light, const TerrainRenderSettings& renderSettings, const TerrainView& view,
	const HeightField& map, bool brushOn, bool anyStroke, float activeRadiusTexels)
{
	hoverTexel.reset();
	brushOutline.clear();
	const ImGuiIO& io = ImGui::GetIO();
	//Over a panel only while no stroke runs: a stroke dragged over a panel goes on (ImGui does not take a button pressed over the scene)
	if (!brushOn || map.Empty() || camera.MouseControl() || !ImGui::IsMousePosValid() || (io.WantCaptureMouse && !anyStroke)) {
		depthRead.Cancel();
		lastPick.reset();
		return;
	}
	//The matrices the terrain was drawn with, also the top-down camera of the 2D map
	const FrameUniforms::Block block = TerrainView::FrameBlock(camera, light, renderSettings, view.GetFlatViewMin(), view.GetFlatViewMax());
	const ViewportProjector projector(block.projection * block.view);
	const glm::ivec2 pixel(glm::floor(projector.CursorPixel()));
	if (!projector.Contains(pixel)) {
		depthRead.Cancel();
		lastPick.reset();
		return;
	}
	const glm::mat4& viewProjection = projector.ViewProjection();
	const glm::ivec4& viewportRect = projector.Viewport();
	const glm::ivec2 size(map.GetWidth(), map.GetHeight());
	//One pixel of the terrain drawn in an earlier frame: glReadPixels here waited for the GPU to finish this frame's drawing, every frame.
	//A read of another viewport or map size is dropped; a new one starts once the last has arrived
	if (depthRead.Pending() && depthRead.Ready()) {
		float depth = 1.0f;
		if (depthRead.Take(&depth, sizeof(depth)) && depthPick.viewport == viewportRect && depthPick.mapSize == size
			&& ImGui::GetFrameCount() - depthPick.frame <= maxPickAge) {
			lastPick = sculpt::PickTexel(glm::vec2(depthPick.pixel) + 0.5f, depth, depthPick.viewport, depthPick.viewProjection, renderSettings.modelScale,
				size);
		}
		else {
			lastPick.reset();
		}
	}
	if (!depthRead.Pending()) {
		depthRead.StartPixels(pixel, glm::ivec2(1), GL_DEPTH_COMPONENT, GL_FLOAT, sizeof(float));
		depthPick = { pixel, viewProjection, viewportRect, size, ImGui::GetFrameCount() };
	}
	hoverTexel = lastPick;
	if (!hoverTexel) {
		return;
	}

	//The outline on the terrain: heights of the map from before a running stroke, close enough for a guide
	for (int i = 0; i < outlinePoints; i++) {
		const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / outlinePoints;
		const glm::vec2 texel = *hoverTexel + activeRadiusTexels * glm::vec2(std::cos(angle), std::sin(angle));
		const glm::ivec2 nearest = glm::clamp(glm::ivec2(glm::round(texel)), glm::ivec2(0), size - 1);
		const glm::vec3 world = sculpt::TexelToWorld(texel, map.At(nearest.x, nearest.y), renderSettings.heightScale, renderSettings.modelScale, size);
		if (const std::optional<ImVec2> point = projector.Project(world)) {
			brushOutline.push_back(*point);
		}
	}
	outlineClipMin = projector.ClipMin();
	outlineClipMax = projector.ClipMax();
}

void MapBrushController::UpdateSculpt(bool pressed, bool cancel, const Camera& camera, bool active, bool busy, float deltaTime,
	const HeightField& map, float mapMin, float mapMax, float metresPerUnit, TerrainView& view,
	const std::function<void(HeightField&&, const std::string&)>& applyEdit,
	const std::function<void(const std::string&, bool)>& setStatus)
{
	const bool canPaint = activeBrush == ActiveBrush::SCULPT && active && !map.Empty() && !camera.MouseControl();
	if (stroke && cancel) {
		CancelStroke(map, view, setStatus);
		return;
	}
	if (stroke) {
		//Let go, also outside the window or after losing the focus (ImGui releases the buttons then), or the mode left
		if (!paintHeld || !canPaint) {
			FinishStroke(map, metresPerUnit, view, applyEdit, setStatus);
			return;
		}
	}
	else {
		if (!pressed || !canPaint || !hoverTexel || busy) {
			return;
		}
		//The map keeps its units during a stroke (colours, Height scale and isolines stay put); raising may go above 1.5 units, with room for a long
		//stroke (a flat map has 1 m units), and letting go fits the units to the map again (ApplyEdit -> ShowMetres)
		float limit = 1.5f;
		if (!TowardsTarget(brush.brush)) {
			const float largest = std::max(std::abs(mapMin), std::abs(mapMax)) * metresPerUnit;
			limit = sculpt::StrokeLimit(metresPerUnit, largest, raiseRate);
		}
		const glm::ivec2 size(map.GetWidth(), map.GetHeight());
		const glm::ivec2 texel = glm::clamp(glm::ivec2(glm::round(*hoverTexel)), glm::ivec2(0), size - 1);
		try {
			stroke = Stroke{ map.At(texel.x, texel.y), ++strokeSeed, false, limit };
		}
		catch (const std::bad_alloc&) {
			setStatus("Sculpt: not enough memory for the history step", true);
			return;
		}
	}
	//Cursor over the sky or off the map: this frame paints nothing
	if (!hoverTexel) {
		return;
	}
	const float dt = std::clamp(deltaTime, 0.0f, longestFrame);
	sculpt::BrushConfig config = brush;
	if (paintInvert && config.brush == sculpt::Brush::RAISE) {
		config.brush = sculpt::Brush::LOWER;
	}
	else if (paintInvert && config.brush == sculpt::Brush::LOWER) {
		config.brush = sculpt::Brush::RAISE;
	}
	sculpt::Dab dab;
	dab.center = *hoverTexel;
	if (TowardsTarget(config.brush)) {
		config.strength = smoothRate;
		dab.amount = std::min(smoothRate * dt, 1.0f);
	}
	else {
		config.strength = raiseRate;
		dab.amount = raiseRate * dt / metresPerUnit;
	}
	dab.target = stroke->target;
	dab.seed = stroke->seed;
	//Draw gives the terrain culling the same bound; after the stroke the units follow the new highest point
	dab.limit = stroke->limit;
	//The surface map follows only the square of the dab, not the whole map every frame
	const glm::ivec2 size(map.GetWidth(), map.GetHeight());
	sculptor.Apply(config, dab, view.LayerTextureRegion(TerrainView::Layer::TERRAIN, size.x, size.y, sculpt::Area(dab, config.radius, size)));
	stroke->painted = true;
}

void MapBrushController::FinishStroke(const HeightField& map, float metresPerUnit, TerrainView& view,
	const std::function<void(HeightField&&, const std::string&)>& applyEdit,
	const std::function<void(const std::string&, bool)>& setStatus)
{
	Stroke finished = std::move(*stroke);
	stroke.reset();
	if (!finished.painted) {
		return;
	}
	const std::string label = std::string("Sculpt: ") + sculpt::BrushName(brush.brush);
	try {
		HeightField metres = view.ReadLayer(TerrainView::Layer::TERRAIN);
		for (size_t i = 0; i < metres.Size(); i++) {
			metres[i] *= metresPerUnit;
		}
		applyEdit(std::move(metres), label);
		setStatus(label, false);
	}
	catch (const std::bad_alloc&) {
		//The GPU shows the stroke, the CPU map does not have it: back to the map
		view.SetLayer(TerrainView::Layer::TERRAIN, map);
		setStatus(label + " failed: not enough memory", true);
	}
}

void MapBrushController::CancelStroke(const HeightField& map, TerrainView& view, const std::function<void(const std::string&, bool)>& setStatus)
{
	//The CPU map is the state before the stroke: the GPU layer goes back to it, no history step
	stroke.reset();
	view.SetLayer(TerrainView::Layer::TERRAIN, map);
	setStatus("Sculpt stroke cancelled", false);
}

void MapBrushController::ImGuiSculpt(bool busy)
{
	ImGui::SeparatorText("Sculpt");
	bool sculptOn = activeBrush == ActiveBrush::SCULPT;
	if (ImGui::Checkbox("Sculpt with the mouse", &sculptOn)) {
		activeBrush = sculptOn ? ActiveBrush::SCULPT : ActiveBrush::NONE;
	}
	ImGui::SetItemTooltip("Left button paints on the terrain, in 3D and on the 2D map");
	if (!sculptOn) {
		return;
	}
	ImGui::BeginDisabled(busy);
	const sculpt::Brush brushes[] = { sculpt::Brush::RAISE, sculpt::Brush::LOWER, sculpt::Brush::SMOOTH, sculpt::Brush::FLATTEN, sculpt::Brush::NOISE };
	for (size_t i = 0; i < std::size(brushes); i++) {
		if (i > 0) {
			ImGui::SameLine();
		}
		if (ImGui::RadioButton(sculpt::BrushName(brushes[i]), brush.brush == brushes[i])) {
			brush.brush = brushes[i];
		}
	}
	ImGui::SliderFloat("Radius (px)##sculpt", &brush.radius, 1.0f, largestRadius, "%.0f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	if (TowardsTarget(brush.brush)) {
		ImGui::SliderFloat("Speed##sculpt", &smoothRate, 0.0f, 10.0f, "%.2f /s", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip(brush.brush == sculpt::Brush::FLATTEN
			? "Part of the way to the height where the stroke started, per second"
			: "Part of the way to the average of the neighbours, per second");
	}
	else {
		ImGui::SliderFloat("Strength (m/s)##sculpt", &raiseRate, 0.1f, 1000.0f, "%.1f m/s", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	}
	ImGui::SliderFloat("Hardness##sculpt", &brush.hardness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Full strength up to this part of the radius, then a smooth fall to the edge");
	if (brush.brush == sculpt::Brush::NOISE) {
		ImGui::SliderFloat("Noise scale (px)##sculpt", &brush.noiseScale, 1.0f, 256.0f, "%.0f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	}
	ImGui::EndDisabled();
	ImGui::TextDisabled("Left button: paint, Ctrl: raise <-> lower, Shift + wheel: radius");
}
