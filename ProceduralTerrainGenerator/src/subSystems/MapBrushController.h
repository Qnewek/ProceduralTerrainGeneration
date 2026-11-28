#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "glm/glm.hpp"
#include "imgui.h"

#include "AsyncRead.h"
#include "Camera.h"
#include "GpuSculpt.h"
#include "Grid.h"
#include "LightSource.h"
#include "Sculpt.h"
#include "TerrainView.h"

//Mouse brushes of the "Imported map" mode: mutually exclusive active brush (Sculpt, Biome paint, Plant brush),
//shared mouse capture and async depth picking under the cursor, outline projection and GpuSculpt strokes
class MapBrushController
{
public:
	enum class ActiveBrush { NONE, SCULPT, BIOME, PLANT };

	bool Initialize();
	void ReloadShaders() { sculptor.ReloadShaders(); }
	//Clears any running stroke and picking state (for a new map); keeps the active brush selection
	void Reset();

	ActiveBrush Active() const { return activeBrush; }
	void SetActive(ActiveBrush _brush) { activeBrush = _brush; }
	bool IsActive(ActiveBrush _brush) const { return activeBrush == _brush; }
	bool AnyActive(bool biomesOn) const
	{
		return activeBrush == ActiveBrush::SCULPT || activeBrush == ActiveBrush::PLANT
			|| (activeBrush == ActiveBrush::BIOME && biomesOn);
	}

	bool SculptStrokeActive() const { return stroke.has_value(); }
	float HeightBound() const { return stroke ? stroke->limit : 1.5f; }
	float SculptRadius() const { return brush.radius; }
	const std::optional<glm::vec2>& HoverTexel() const { return hoverTexel; }

	bool TakePress();
	bool TakeCancel();
	bool Held() const { return paintHeld; }
	bool Invert() const { return paintInvert; }

	//Reads the mouse/keyboard input of the ImGui frame; @return Shift+wheel delta when brushOn and not Sculpt
	float CaptureInput(bool brushOn);
	//Draws the brush outline on the background draw list when brushOn
	void DrawOutline(bool brushOn, ImU32 outlineColor) const;
	ImU32 SculptOutlineColor() const;

	//After the terrain is drawn: the texel under the cursor and the outline of the brush around it
	void PickUnderCursor(Camera& camera, LightSource& light, const TerrainRenderSettings& renderSettings, const TerrainView& view,
		const HeightField& map, bool brushOn, bool anyStroke, float activeRadiusTexels);

	//Starts, continues or ends a sculpt stroke (GL thread)
	void UpdateSculpt(bool pressed, bool cancel, const Camera& camera, bool active, bool busy, float deltaTime, const HeightField& map,
		float mapMin, float mapMax, float metresPerUnit, TerrainView& view,
		const std::function<void(HeightField&&, const std::string&)>& applyEdit,
		const std::function<void(const std::string&, bool)>& setStatus);

	//The Sculpt section of the Edit tab
	void ImGuiSculpt(bool busy);

private:
	struct Stroke {
		float target = 0.0f;	//FLATTEN: map units under the cursor where the stroke started
		uint32_t seed = 0;		//NOISE
		bool painted = false;	//a dab was applied; a click without one leaves no history step
		float limit = 1.5f;		//largest |height| in map units the stroke may paint; the terrain culling gets the same bound
	};

	struct DepthPick {
		glm::ivec2 pixel = glm::ivec2(0);
		glm::mat4 viewProjection = glm::mat4(1.0f);
		glm::ivec4 viewport = glm::ivec4(0);
		glm::ivec2 mapSize = glm::ivec2(0);
		int frame = 0;		//ImGui frame the read started in; older than maxPickAge frames = dropped (the mode was left meanwhile)
	};

	void FinishStroke(const HeightField& map, float metresPerUnit, TerrainView& view,
		const std::function<void(HeightField&&, const std::string&)>& applyEdit,
		const std::function<void(const std::string&, bool)>& setStatus);
	void CancelStroke(const HeightField& map, TerrainView& view, const std::function<void(const std::string&, bool)>& setStatus);

	ActiveBrush activeBrush = ActiveBrush::NONE;
	sculpt::BrushConfig brush;
	//BrushConfig::strength of the two kinds of brushes, kept apart (they have different units)
	float raiseRate = 10.0f;	//RAISE, LOWER, NOISE: metres per second
	float smoothRate = 2.0f;	//SMOOTH, FLATTEN: part of the way per second
	GpuSculpt sculptor;
	//Map texel under the cursor, from the depth of the scene drawn in the last frame
	std::optional<glm::vec2> hoverTexel;
	//The depth under the cursor, read without waiting for the GPU
	AsyncRead depthRead;
	DepthPick depthPick;
	static constexpr int maxPickAge = 3;
	std::optional<glm::vec2> lastPick;
	std::optional<Stroke> stroke;
	uint32_t strokeSeed = 0;
	//Mouse input of the last ImGui frame (Update runs before the next one): the left button went down over the scene, is held
	bool paintPressed = false, paintHeld = false, paintInvert = false;
	bool strokeCancelPressed = false;	//Esc during a sculpt stroke: back to the map before it
	//Outline of the brush on the terrain, ImGui coordinates, and the viewport it is clipped to
	std::vector<ImVec2> brushOutline;
	ImVec2 outlineClipMin{}, outlineClipMax{};
};
