#include "SplineEditorPanel.h"

#include <algorithm>
#include <vector>

#include "imgui.h"

#include "SplineSampling.h"

namespace splineplot {
	int PointUnderMouse(int count, const std::function<ImPlotPoint(int)>& at)
	{
		if (!ImPlot::IsPlotHovered()) {
			return -1;
		}
		const ImVec2 mouse = ImGui::GetMousePos();
		for (int i = 0; i < count; i++) {
			const ImPlotPoint point = at(i);
			const ImVec2 p = ImPlot::PlotToPixels(point.x, point.y);
			const float dx = p.x - mouse.x, dy = p.y - mouse.y;
			if (dx * dx + dy * dy <= pickRadius * pickRadius) {
				return i;
			}
		}
		return -1;
	}

	double DraggedX(double mouseX, double left, double right)
	{
		return std::clamp(mouseX, left + minGap, right - minGap);
	}

	bool FitsBetween(double mouseX, double left, double right)
	{
		return mouseX - left >= minGap && right - mouseX >= minGap;
	}
}

bool SplineEditorPanel::Draw(SplinePoints& spline, const char* xLabel, const char* yLabel)
{
	const double xmin = -1.0, xmax = 1.0;
	//Points stay in [0, 1]; the view shows a little more, where a cubic curve can overshoot
	const double ymin = 0.0, ymax = 1.0;
	bool changed = false;
	if (!ImPlot::BeginPlot("##plot", ImVec2(-1, 320), ImPlotFlags_NoMenus | ImPlotFlags_NoLegend)) {
		return false;
	}
	ImPlot::SetupAxis(ImAxis_X1, xLabel, ImPlotAxisFlags_Lock);
	ImPlot::SetupAxis(ImAxis_Y1, yLabel, ImPlotAxisFlags_Lock);
	ImPlot::SetupAxisLimits(ImAxis_X1, xmin, xmax, ImGuiCond_Always);
	ImPlot::SetupAxisLimits(ImAxis_Y1, ymin - 0.1, ymax + 0.1, ImGuiCond_Always);

	//The curve the generation uses, sampled the same way as for the GPU
	constexpr int curveSamples = 256;
	const std::vector<float> curve = SampleSpline(spline, curveSamples);
	std::vector<float> curveX(curveSamples);
	for (int i = 0; i < curveSamples; i++) {
		curveX[i] = -1.0f + 2.0f * i / (curveSamples - 1);
	}
	ImPlot::PlotLine("Spline", curveX.data(), curve.data(), curveSamples);
	ImPlot::PlotScatter("Points", spline.x.data(), spline.y.data(), static_cast<int>(spline.x.size()));

	const ImPlotPoint mouse = ImPlot::GetPlotMousePos();
	const int hovered = splineplot::PointUnderMouse(static_cast<int>(spline.x.size()), [&](int i) { return ImPlotPoint(spline.x[i], spline.y[i]); });
	const int last = static_cast<int>(spline.x.size()) - 1;

	if (dragged == -1 && hovered != -1 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
		dragged = hovered;
	}
	if (dragged != -1) {
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && dragged <= last) {
			//The end points stay at -1 and 1, so the spline covers the whole noise range
			if (dragged != 0 && dragged != last) {
				spline.x[dragged] = splineplot::DraggedX(mouse.x, spline.x[dragged - 1], spline.x[dragged + 1]);
			}
			spline.y[dragged] = std::clamp(mouse.y, ymin, ymax);
			changed = true;
		}
		else {
			dragged = -1;
		}
	}
	else if (hovered != -1 && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
		//The end points and the minimum of 3 points stay
		if (hovered != 0 && hovered != last && spline.x.size() > 3) {
			spline.x.erase(spline.x.begin() + hovered);
			spline.y.erase(spline.y.begin() + hovered);
			changed = true;
		}
	}
	else if (hovered == -1 && ImPlot::IsPlotHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		//Inserted where it keeps x ascending, if there is room next to the neighbours
		const auto next = std::upper_bound(spline.x.begin(), spline.x.end(), mouse.x);
		if (next != spline.x.begin() && next != spline.x.end() && splineplot::FitsBetween(mouse.x, *(next - 1), *next)) {
			const auto index = next - spline.x.begin();
			spline.x.insert(next, mouse.x);
			spline.y.insert(spline.y.begin() + index, std::clamp(mouse.y, ymin, ymax));
			changed = true;
		}
	}

	if (dragged != -1 || hovered != -1) {
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	}
	ImPlot::EndPlot();
	return changed;
}
