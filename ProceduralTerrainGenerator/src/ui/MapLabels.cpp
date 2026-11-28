#include "MapLabels.h"

#include <cfloat>

#include "ViewportProjector.h"

void MapLabels::Place(const glm::mat4& viewProjection, const std::vector<std::pair<float, std::string>>& maps, glm::vec2 center, float halfDepth, float top,
	float modelScale)
{
	const ViewportProjector projector(viewProjection);
	for (const auto& [offsetX, text] : maps) {
		if (const std::optional<ImVec2> point = projector.Project(modelScale * glm::vec3(center.x + offsetX, top, center.y - halfDepth), true)) {
			labels.push_back({ *point, text });
		}
	}
	//Kept for ImGuiDraw: the viewport rectangle in ImGui coordinates, labels outside of it are clipped
	clipMin = projector.ClipMin();
	clipMax = projector.ClipMax();
}

void MapLabels::ImGuiDraw() const
{
	if (labels.empty()) {
		return;
	}
	//The background list draws over the 3D scene and under the panels
	ImDrawList* drawList = ImGui::GetBackgroundDrawList();
	ImFont* font = ImGui::GetFont();
	const float size = ImGui::GetFontSize() * 1.3f;
	const ImVec2 padding(6.0f, 3.0f);
	drawList->PushClipRect(clipMin, clipMax, true);
	for (const Label& label : labels) {
		const ImVec2 textSize = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label.text.c_str());
		//Centered over the top edge of the map, just above it
		const ImVec2 textPos(label.position.x - textSize.x * 0.5f, label.position.y - textSize.y - padding.y * 2.0f - 4.0f);
		drawList->AddRectFilled(ImVec2(textPos.x - padding.x, textPos.y - padding.y), ImVec2(textPos.x + textSize.x + padding.x, textPos.y + textSize.y + padding.y),
			IM_COL32(0, 0, 0, 170), 4.0f);
		drawList->AddText(font, size, textPos, IM_COL32(255, 255, 255, 255), label.text.c_str());
	}
	drawList->PopClipRect();
}
