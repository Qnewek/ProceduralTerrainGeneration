#pragma once

#include <optional>

#include "glm/glm.hpp"
#include "imgui.h"

//Projects world positions of the scene drawn this frame to ImGui points (labels, brush outlines and dots drawn over the scene).
//The viewport is in framebuffer pixels with its origin at the bottom left, ImGui counts window points from the top left
class ViewportProjector
{
public:
	//Reads the GL viewport of the scene and the display size of ImGui; call after the scene was drawn into the viewport
	//@param viewProjection - the matrices the scene was drawn with (TerrainView::FrameBlock, also the top-down camera of the 2D map)
	explicit ViewportProjector(const glm::mat4& viewProjection);

	//ImGui point of a world position; none behind the camera, or with depthClip outside the depth range of the view
	std::optional<ImVec2> Project(glm::vec3 world, bool depthClip = false) const;
	//Normalized device coordinates (x, y) of a world position, without a check of its side of the camera
	glm::vec2 Ndc(glm::vec3 world) const;
	//The viewport rectangle in ImGui points, for clipping what is drawn over the scene
	ImVec2 ClipMin() const;
	ImVec2 ClipMax() const;
	//x, y, width, height in framebuffer pixels, origin at the bottom left (as glViewport)
	const glm::ivec4& Viewport() const { return viewport; }
	const glm::mat4& ViewProjection() const { return viewProjection; }
	//The mouse cursor in framebuffer pixels, origin at the bottom left
	glm::vec2 CursorPixel() const;
	//true if a framebuffer pixel lies in the viewport
	bool Contains(glm::ivec2 pixel) const;

private:
	glm::mat4 viewProjection;
	glm::ivec4 viewport = glm::ivec4(0);
	glm::vec2 scale = glm::vec2(1.0f);		//framebuffer pixels per ImGui point
	float framebufferHeight = 0.0f;
};
