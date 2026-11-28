#include "ViewportProjector.h"

#include <GL/glew.h>

ViewportProjector::ViewportProjector(const glm::mat4& _viewProjection) : viewProjection(_viewProjection)
{
	glGetIntegerv(GL_VIEWPORT, &viewport.x);
	const ImGuiIO& io = ImGui::GetIO();
	scale = glm::vec2(io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
	framebufferHeight = io.DisplaySize.y * scale.y;
}

std::optional<ImVec2> ViewportProjector::Project(glm::vec3 world, bool depthClip) const
{
	const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
	//Behind the camera
	if (clip.w <= 1e-4f) {
		return std::nullopt;
	}
	const glm::vec3 ndc = glm::vec3(clip) / clip.w;
	if (depthClip && (ndc.z < -1.0f || ndc.z > 1.0f)) {
		return std::nullopt;
	}
	const float x = viewport.x + (ndc.x * 0.5f + 0.5f) * viewport.z;
	const float y = framebufferHeight - (viewport.y + (ndc.y * 0.5f + 0.5f) * viewport.w);
	return ImVec2(x / scale.x, y / scale.y);
}

glm::vec2 ViewportProjector::Ndc(glm::vec3 world) const
{
	const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
	return glm::vec2(clip) / clip.w;
}

ImVec2 ViewportProjector::ClipMin() const
{
	return ImVec2(viewport.x / scale.x, (framebufferHeight - viewport.y - viewport.w) / scale.y);
}

ImVec2 ViewportProjector::ClipMax() const
{
	return ImVec2((viewport.x + viewport.z) / scale.x, (framebufferHeight - viewport.y) / scale.y);
}

glm::vec2 ViewportProjector::CursorPixel() const
{
	const ImGuiIO& io = ImGui::GetIO();
	return glm::vec2(io.MousePos.x * scale.x, framebufferHeight - io.MousePos.y * scale.y);
}

bool ViewportProjector::Contains(glm::ivec2 pixel) const
{
	return pixel.x >= viewport.x && pixel.y >= viewport.y && pixel.x < viewport.x + viewport.z && pixel.y < viewport.y + viewport.w;
}
