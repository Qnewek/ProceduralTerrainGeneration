//Edit tab of the "Imported map" mode: operations on the working copy, the history and the sea level (part of MapImportSys)
#include "MapImportSys.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <new>
#include <string>

#include "imgui.h"

#include "ErosionPanel.h"
#include "TextureClass.h"

HeightField MapImportSys::WorkingMetres() const
{
	HeightField metres = map;
	for (size_t i = 0; i < metres.Size(); i++) {
		metres[i] *= metresPerUnit;
	}
	return metres;
}

void MapImportSys::ShowMetres(HeightField metres)
{
	const float exaggeration = renderSettings.heightScale / trueHeightScale;
	//The original back in metres, so that both get the same new unit
	for (size_t i = 0; i < original.Size(); i++) {
		original[i] *= metresPerUnit;
	}
	const float unit = ToUnits(metres, original);
	ShowUnits(std::move(metres), unit, pixelMetres);
	renderSettings.heightScale = trueHeightScale * exaggeration;
	session.MarkDirty();
	OnMapChanged();
}

void MapImportSys::PushHistory(mapedit::Step step)
{
	const size_t stepBytes = (step.map ? step.map->Size() * sizeof(float) : 0)
		+ (step.paint ? step.paint->Bytes() : 0)
		+ (step.plants ? step.plants->Bytes() : 0);
	if (history.Push(std::move(step))) {
		historyNote.clear();
	}
	else {
		historyNote = "History off: one step needs " + std::to_string((stepBytes + (1 << 20) - 1) >> 20) + " MB, more than the history memory";
	}
}

void MapImportSys::ApplyEdit(HeightField metres, std::optional<float> seaLevel, mapedit::Step before)
{
	//The first change keeps the map it started from as the original
	if (original.Empty()) {
		original = map;
	}
	const size_t stepBytes = before.map ? before.map->Size() * sizeof(float) : 0;
	const bool pushed = history.Push(std::move(before));
	if (pushed) {
		historyNote.clear();
	}
	else {
		historyNote = "History off: one step needs " + std::to_string((stepBytes + (1 << 20) - 1) >> 20) + " MB, more than the history memory";
	}
	const std::optional<float> seaKept = seaLevelMetres;
	seaLevelMetres = seaLevel;
	try {
		ShowMetres(std::move(metres));
	}
	catch (const std::bad_alloc&) {
		//ShowMetres allocates only before it replaces the map (an edit keeps the map size, so no new textures; the river water upload
		//catches its own failure), so the map did not change: a step undoing it would undo nothing. Callers restore the GPU layer and report
		seaLevelMetres = seaKept;
		if (pushed) {
			history.DropLast();
		}
		throw;
	}
}

void MapImportSys::SetSeaLevel(std::optional<float> metres, std::optional<float> before)
{
	history.Push({ "Sea level", std::nullopt, before });
	seaLevelMetres = metres;
	session.MarkDirty();
	OnMapChanged();
}

void MapImportSys::StepHistory(bool redo)
{
	if (Busy() || map.Empty() || !(redo ? history.CanRedo() : history.CanUndo())) {
		return;
	}
	const std::string label = redo ? history.RedoLabel() : history.UndoLabel();
	//A copy of the map in metres only for a step that swaps it (a sea or paint step of an 8192² map would copy 256 MB for nothing)
	HeightField metres = (redo ? history.RedoHoldsMap() : history.UndoHoldsMap()) ? WorkingMetres() : HeightField();
	std::optional<float> sea = seaLevelMetres;
	//Moved, not copied (2 bytes a texel); back in place unless the step swapped it
	biomepaint::Layer paint = std::move(biomes.PaintMutable());
	const std::optional<mapedit::Restored> restored = redo ? history.Redo(metres, sea, paint, vegetation.PlacedMutable())
		: history.Undo(metres, sea, paint, vegetation.PlacedMutable());
	if (!restored || !restored->paint) {
		biomes.PaintMutable() = std::move(paint);
	}
	if (restored && restored->plants) {
		vegetation.MarkPlacedUploadStale();
		session.MarkDirty();
	}
	if (!restored) {
		return;
	}
	seaLevelMetres = sea;
	//A step of painted biomes leaves the map and its climate alone
	if (restored->map) {
		ShowMetres(std::move(metres));
	}
	else if (restored->seaLevel) {
		//As SetSeaLevel: the map and its units stay, the climate and the rivers follow the sea
		session.MarkDirty();
		OnMapChanged();
	}
	if (restored->paint) {
		biomes.UsePaint(std::move(paint), glm::ivec2(map.GetWidth(), map.GetHeight()));
		session.MarkDirty();
	}
	SetEditStatus((redo ? "Redone: " : "Undone: ") + label, false);
}

void MapImportSys::StartEdit(const std::string& label, std::function<void(HeightField&)> operation)
{
	if (Busy() || map.Empty()) {
		return;
	}
	const uint64_t version = session.MapVersion();
	try {
		editJob.Start([metres = WorkingMetres(), label, operation = std::move(operation), version]() mutable {
			EditResult result;
			result.label = label;
			result.version = version;
			auto start = std::chrono::steady_clock::now();
			//An exception would come back in future.get() on the main thread and end the app
			try {
				operation(metres);
				result.metres = std::move(metres);
			}
			catch (const std::bad_alloc&) {
				result.error = "not enough memory";
			}
			catch (const std::exception& e) {
				result.error = e.what();
			}
			result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			return result;
		});
		SetEditStatus(label + "...", false);
	}
	catch (const std::bad_alloc&) {
		SetEditStatus(label + " failed: not enough memory", true);
	}
	catch (const std::exception& e) {
		SetEditStatus(label + " failed: " + e.what(), true);
	}
}

void MapImportSys::FinishEdit(EditResult& result)
{
	if (!result.error.empty()) {
		SetEditStatus(result.label + " failed: " + result.error, true);
		return;
	}
	if (result.version != session.MapVersion()) {
		SetEditStatus("Dropped " + result.label + ": the map changed while it ran", true);
		return;
	}
	try {
		mapedit::Step before{ result.label, WorkingMetres(), seaLevelMetres };
		ApplyEdit(std::move(result.metres), seaLevelMetres, std::move(before));
	}
	catch (const std::bad_alloc&) {
		//ApplyEdit leaves the map, the sea level and the history as they were
		SetEditStatus(result.label + " failed: not enough memory", true);
		return;
	}
	char text[64];
	std::snprintf(text, sizeof(text), " done in %.0f ms", result.ms);
	SetEditStatus(result.label + text, false);
}

void MapImportSys::Erode()
{
	if (map.Empty()) {
		return;
	}
	if (Busy()) {
		//Replaces "Eroding...": the button was pressed in the frame the other operation started
		SetEditStatus("Erosion: wait until the current operation finishes", true);
		return;
	}
	const char* method = ErosionMethodName(erosionConfig.method);
	const std::string label = std::string("Erosion (") + method + ")";
	auto start = std::chrono::steady_clock::now();
	try {
		const float scale = mapedit::ErosionScale(pixelMetres.x);
		HeightField heights = WorkingMetres();
		float largest = 0.0f;
		for (size_t i = 0; i < heights.Size(); i++) {
			heights[i] *= scale;
			largest = std::max(largest, std::abs(heights[i]));
		}
		//Droplets keep the map in a fixed point buffer (GpuErosion, 2^-24 steps)
		if (erosionConfig.method == erosion::Method::DROPLETS && largest > 127.0f) {
			SetEditStatus("Droplets need heights within 127 erosion units (this map reaches " + std::to_string(static_cast<int>(largest))
				+ "); use pipes", true);
			return;
		}
		const int width = heights.GetWidth(), height = heights.GetHeight();
		TextureClass source(width, height, GL_R32F), target(width, height, GL_R32F);
		source.Upload(heights.Data(), GL_RED, GL_FLOAT);
		erosion->Erode(erosionConfig, source, target, erosionRuns++);
		target.Read(GL_RED, GL_FLOAT, static_cast<int>(heights.Size() * sizeof(float)), heights.Data());
		for (size_t i = 0; i < heights.Size(); i++) {
			heights[i] /= scale;
		}
		ApplyEdit(std::move(heights), seaLevelMetres, { label, WorkingMetres(), seaLevelMetres });
	}
	catch (const std::bad_alloc&) {
		SetEditStatus(label + " failed: not enough memory", true);
		return;
	}
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	char text[64];
	std::snprintf(text, sizeof(text), " done in %.0f ms", ms);
	SetEditStatus(label + text, false);
}

void MapImportSys::SetEditStatus(const std::string& text, bool isError)
{
	editStatus = text;
	editStatusIsError = isError;
}

void MapImportSys::HistoryImGui()
{
	const bool busy = Busy();
	ImGui::BeginDisabled(busy || !history.CanUndo());
	if (ImGui::Button(history.CanUndo() ? ("Undo " + history.UndoLabel() + "###undo").c_str() : "Undo###undo")) {
		StepHistory(false);
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Ctrl+Z");
	ImGui::SameLine();
	ImGui::BeginDisabled(busy || !history.CanRedo());
	if (ImGui::Button(history.CanRedo() ? ("Redo " + history.RedoLabel() + "###redo").c_str() : "Redo###redo")) {
		StepHistory(true);
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Ctrl+Y or Ctrl+Shift+Z");

	ImGui::Text("History: %.0f of %d MB", static_cast<double>(history.Bytes()) / (1 << 20), historyMegabytes);
	ImGui::SliderInt("History memory (MB)", &historyMegabytes, 256, 8192);
	//On release: dragging down and back up would drop steps on the way
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		history.SetLimit(static_cast<size_t>(historyMegabytes) << 20);
	}
	ImGui::SetItemTooltip("The oldest steps are dropped to fit; the original is always kept");
	if (!historyNote.empty()) {
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s", historyNote.c_str());
	}
}

void MapImportSys::EditImGui()
{
	if (map.Empty()) {
		ImGui::TextWrapped("Load a map or open a project first.");
		return;
	}
	HistoryImGui();
	if (!editStatus.empty()) {
		if (editStatusIsError) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
		}
		ImGui::TextWrapped("%s", editStatus.c_str());
		if (editStatusIsError) {
			ImGui::PopStyleColor();
		}
	}
	brushes.ImGuiSculpt(Busy());

	ImGui::BeginDisabled(Busy() || erodeRequested);
	ImGui::SeparatorText("Erosion");
	ImGui::TextDisabled("Heights in map pixels: erosion unit 1 = %.1f m", pixelMetres.x * mapedit::erosionTexelsPerUnit);
	ErosionParametersImGui(erosionConfig);
	if (ImGui::Button("Erode")) {
		erodeRequested = true;
		SetEditStatus("Eroding...", false);
	}

	ImGui::SeparatorText("Smooth");
	ImGui::SliderInt("Radius (px)##smooth", &smoothRadius, 1, 64);
	ImGui::SliderFloat("Strength##smooth", &smoothStrength, 0.0f, 1.0f);
	if (ImGui::Button("Smooth map")) {
		const int radius = smoothRadius;
		const float strength = smoothStrength;
		StartEdit("Smooth", [radius, strength](HeightField& m) { mapedit::Smooth(m, radius, strength); });
	}

	ImGui::SeparatorText("Scale heights");
	ImGui::DragFloat("Factor##scale", &scaleFactor, 0.01f, 0.1f, 10.0f, "x%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::DragFloat("Offset (m)##scale", &scaleOffset, 1.0f, -10000.0f, 10000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Height = height * factor + offset");
	if (ImGui::Button("Scale heights")) {
		const float factor = scaleFactor, offset = scaleOffset;
		StartEdit("Scale heights", [factor, offset](HeightField& m) { mapedit::Rescale(m, factor, offset); });
	}

	ImGui::SeparatorText("Original");
	ImGui::BeginDisabled(original.Empty());
	if (ImGui::Button("Revert to original")) {
		try {
			HeightField metres = original;
			for (size_t i = 0; i < metres.Size(); i++) {
				metres[i] *= metresPerUnit;
			}
			ApplyEdit(std::move(metres), seaLevelMetres, { "Revert to original", WorkingMetres(), seaLevelMetres });
			SetEditStatus("Reverted to the original", false);
		}
		catch (const std::bad_alloc&) {
			SetEditStatus("Revert to original failed: not enough memory", true);
		}
	}
	ImGui::EndDisabled();
	if (original.Empty()) {
		ImGui::SameLine();
		ImGui::TextDisabled("(the map is the original)");
	}
	ImGui::EndDisabled();

	//Sea level and rivers wait for a running save too: it marks the project saved when it finishes, and a change made meanwhile would not be in it
	ImGui::BeginDisabled(Busy());
	ImGui::SeparatorText("Sea level");
	const float lowest = mapMin * metresPerUnit, highest = mapMax * metresPerUnit;
	bool sea = seaLevelMetres.has_value();
	if (ImGui::Checkbox("Sea", &sea)) {
		SetSeaLevel(sea ? std::optional<float>(std::clamp(0.0f, lowest, highest)) : std::nullopt, seaLevelMetres);
	}
	if (seaLevelMetres) {
		const float span = std::max(highest - lowest, 1.0f);
		const float previous = *seaLevelMetres;
		float level = previous;
		//Water follows the slider at once; the history step and the rivers wait until it is let go
		if (ImGui::DragFloat("Level (m)##sea", &level, span / 500.0f, lowest - 0.1f * span, highest + 0.1f * span, "%.1f m")) {
			seaLevelMetres = level;
		}
		if (ImGui::IsItemActivated()) {
			seaBefore = previous;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			history.Push({ "Sea level", std::nullopt, seaBefore });
			session.MarkDirty();
			OnMapChanged();
		}
	}
	if (hydrology.ImGuiDraw()) {
		session.MarkDirty();
		OnMapChanged();
	}
	ImGui::EndDisabled();
}
