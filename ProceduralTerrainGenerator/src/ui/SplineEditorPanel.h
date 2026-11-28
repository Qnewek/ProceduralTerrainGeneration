#pragma once

#include <functional>

#include "implot.h"

#include "SplineConfig.h"

//Editing the points of a curve over [-1, 1] in an ImPlot plot, shared by the spline editor of TerrainGen (SplinePoints) and the editor
//of the NESTED method (NestedSplineEditor): picking a point under the mouse, dragging it between its neighbours, adding and removing
namespace splineplot {
	//Distance in pixels at which the mouse picks a point (the axes have different scales)
	constexpr float pickRadius = 10.0f;
	//Smallest distance in x between neighbouring points, keeps x strictly ascending
	constexpr double minGap = 0.01;

	//Index of the point under the mouse in the current plot, -1 if none (or the plot is not hovered)
	//@param at - plot position of point i, as drawn
	int PointUnderMouse(int count, const std::function<ImPlotPoint(int)>& at);
	//x of a dragged inner point: the mouse, kept minGap from its neighbours
	double DraggedX(double mouseX, double left, double right);
	//true if a point can be added at mouseX between left and right (minGap from both)
	bool FitsBetween(double mouseX, double left, double right);
}

//Plot editor of one SplinePoints curve (TerrainGen, LAYERED and SPLINE methods): the curve as the GPU samples it and its points;
//drag a point, double-click to add one, right-click to remove one. The end points stay at x = -1 and 1, at least 3 points, y in [0, 1]
class SplineEditorPanel
{
public:
	//@return true if the spline changed (the terrain has to be generated again)
	bool Draw(SplinePoints& spline, const char* xLabel, const char* yLabel);
	//Drops a drag in progress (another spline is shown)
	void Reset() { dragged = -1; }

private:
	int dragged = -1;
};
