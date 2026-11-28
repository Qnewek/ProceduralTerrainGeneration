#include "MapFileBrowser.h"

#include <algorithm>
#include <cmath>

#include "imgui.h"

#include "DemTools.h"
#include "FileDialog.h"
#include "PathUtf8.h"
#include "utilities.h"

//What the lowest and the highest sample of a file without units (PNG, R16) mean, in the order shown in the UI.
//Files do not store this; a map exported by this app needs the range of the mode it came from. The last entry, "Custom (metres)", is not in the table
static const heightmap::ValueRange valueRanges[] = { heightmap::terrainRange, heightmap::noiseRange };
//Metres of height 1 in the mode each range comes from (TerrainGen shows height 1 as 1024 world units = 256 m, Noise heightmap as 256 = 64 m)
static const float rangeMetresPerUnit[] = { 256.0f, 64.0f };
static const char* valueRangeNames = "[0, 1] (TerrainGen export)\0[-1, 1] (Noise heightmap export)\0Custom (metres)\0";
static constexpr int customRange = 2;
static constexpr int downsampleChoices = 4;		//1, 2, 4, 8

std::filesystem::path MapFileBrowser::Folder() const
{
	//The text field holds UTF-8, a plain std::string would be read in the system code page
	return platform::FromUtf8(folder);
}

void MapFileBrowser::RefreshFiles()
{
	files = heightmap::ListImportable(Folder());
	if (std::find(files.begin(), files.end(), selected) == files.end()) {
		selected.clear();
		inspected = false;
	}
	listed = true;
}

void MapFileBrowser::BrowseForFile()
{
	std::string dialogError;
	const std::optional<std::filesystem::path> file = OpenFileDialog(
		L"Height maps (*.png, *.r16, *.raw, *.tif, *.tiff, *.hgt, *.asc)\0*.png;*.r16;*.raw;*.tif;*.tiff;*.hgt;*.asc\0", Folder(), dialogError);
	if (!file) {
		error = dialogError;
		return;
	}

	//The list follows the chosen folder, unless its path does not fit the text field
	const std::string parent = platform::ToUtf8(file->parent_path());
	if (parent.size() < sizeof(folder)) {
		std::copy(parent.begin(), parent.end(), folder);
		folder[parent.size()] = '\0';
		RefreshFiles();
	}
	//Not loaded right away: a large file may need an area or a downsample first
	Select(*file);
}

void MapFileBrowser::Select(const std::filesystem::path& path)
{
	selected = path;
	std::string inspectError;
	inspected = heightmap::Inspect(path, header, inspectError);
	if (!inspected) {
		error = platform::FileNameUtf8(path) + ": " + inspectError;
		return;
	}
	error.clear();
	//The whole file, reduced as little as needed to fit
	area[0] = area[1] = 0;
	area[2] = header.width;
	area[3] = header.height;
	const int fit = dem::FitDownsample(header.width, header.height);
	downsampleIndex = 0;
	while ((1 << downsampleIndex) < fit && downsampleIndex + 1 < downsampleChoices) {
		downsampleIndex++;
	}
	const heightmap::ImportInfo& info = header.info;
	filePixelMetres = info.pixelSize ? dem::PixelSizeMetres(*info.pixelSize, info.geographic, info.latitude) : glm::dvec2(1.0);
	pixelSize = static_cast<float>((filePixelMetres.x + filePixelMetres.y) / 2.0);
}

MapFileBrowser::LoadOptions MapFileBrowser::OptionsFor(const std::filesystem::path& path) const
{
	LoadOptions options;
	options.custom = selectedRange == customRange;
	options.import.range = options.custom ? heightmap::ValueRange{ customLowest, customHighest } : valueRanges[selectedRange];
	if (inspected && path == selected) {
		options.import.crop = heightmap::PixelRect{ area[0], area[1], area[2], area[3] };
		options.import.downsample = Downsample();
		options.import.epsg = chosenEpsg;
	}
	options.rangeMetresPerUnit = options.custom ? 0.0f : rangeMetresPerUnit[selectedRange];
	options.pixelMetres = static_cast<double>(pixelSize) * options.import.downsample;
	return options;
}

MapFileBrowser::Request MapFileBrowser::ImGuiDraw(bool busy, const std::filesystem::path& loadedPath, bool edited)
{
	if (!listed) {
		RefreshFiles();
	}
	Request request = Request::NONE;

	ImGui::BeginDisabled(busy);
	if (ImGui::Button("Browse...")) {
		BrowseForFile();
	}
	ImGui::EndDisabled();

	if (ImGui::InputText("Folder", folder, sizeof(folder))) {
		RefreshFiles();
	}
	if (ImGui::Button("Refresh list")) {
		RefreshFiles();
	}
	if (files.empty()) {
		ImGui::TextWrapped("No height maps (PNG, R16, RAW, TIFF, HGT, ASC) in this folder.");
	}

	if (ImGui::BeginCombo("File", selected.empty() ? "[none]" : platform::FileNameUtf8(selected).c_str())) {
		for (const std::filesystem::path& file : files) {
			bool isSelected = file == selected;
			if (ImGui::Selectable(platform::FileNameUtf8(file).c_str(), isSelected) && !isSelected) {
				Select(file);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}

	ImGui::BeginDisabled(busy);
	const bool valid = OptionsImGui(loadedPath, edited, request);
	ImGui::EndDisabled();

	ImGui::BeginDisabled(busy || selected.empty() || !valid);
	if (ImGui::Button("Load")) {
		request = Request::LOAD;
	}
	ImGui::EndDisabled();
	if (busy) {
		ImGui::SameLine();
		ImGui::Text("Loading...");
	}

	if (!error.empty()) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
		ImGui::TextWrapped("Error: %s", error.c_str());
		ImGui::PopStyleColor();
	}
	return request;
}

bool MapFileBrowser::OptionsImGui(const std::filesystem::path& loadedPath, bool edited, Request& request)
{
	if (!inspected) {
		return false;
	}
	const heightmap::ImportInfo& info = header.info;
	ImGui::Text("%d x %d, %d-bit%s", header.width, header.height, info.bitsPerSample, info.floatingPoint ? " float" : "");
	if (info.rotated) {
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "Rotated GeoTIFF: its georeference is not supported and is ignored");
	}
	if (info.geographic) {
		ImGui::TextWrapped("Geographic coordinates: no reprojection, pixels in metres at latitude %.2f", info.latitude);
	}
	//Where the map lies, for the land cover of the Biomes tab; coordinates without a named system get one chosen here
	if (info.georeference && info.georeference->epsg == 0) {
		utilities::SystemComboImGui("Coordinate system", chosenEpsg);
		ImGui::TextDisabled("The file does not name the system of its coordinates; land cover is placed in this one.");
	}
	else if (info.georeference) {
		ImGui::TextWrapped("Coordinate system: %s", geo::SystemName(info.georeference->epsg).c_str());
	}
	const double longer = std::max(filePixelMetres.x, filePixelMetres.y);
	if (std::abs(filePixelMetres.x - filePixelMetres.y) > 0.01 * longer) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.3f, 1.0f));
		ImGui::TextWrapped("Pixels are not square: %.2f x %.2f m - the map is shown with their mean", filePixelMetres.x, filePixelMetres.y);
		ImGui::PopStyleColor();
	}

	bool valid = true;
	if (NeedsRange()) {
		//Changing the range of the loaded map reads its file again; the new range applies to it right away. Not once the map is edited:
		//the reload would replace the edits without asking, so the range waits for the next Load (which asks about unsaved changes)
		if (ImGui::Combo("Value range", &selectedRange, valueRangeNames) && loadedPath == selected && selectedRange != customRange && !edited) {
			request = Request::RELOAD;
		}
		if (edited && loadedPath == selected) {
			ImGui::TextDisabled("The map is edited: a new range applies when the file is loaded again.");
		}
		if (selectedRange == customRange) {
			ImGui::InputFloat("Lowest (m)", &customLowest, 0.0f, 0.0f, "%.1f");
			ImGui::InputFloat("Highest (m)", &customHighest, 0.0f, 0.0f, "%.1f");
			if (!(customHighest > customLowest)) {
				ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Highest must be above lowest");
				valid = false;
			}
		}
	}
	if (ImGui::InputFloat("Pixel size (m)", &pixelSize, 0.0f, 0.0f, "%.3f")) {
		pixelSize = std::max(pixelSize, 0.001f);
	}

	ImGui::InputInt4("Area x, y, w, h", area);
	ImGui::SameLine();
	if (ImGui::SmallButton("Whole file")) {
		area[0] = area[1] = 0;
		area[2] = header.width;
		area[3] = header.height;
	}
	ImGui::Combo("Downsample", &downsampleIndex, "1\0" "2\0" "4\0" "8\0");

	const bool areaInside = area[0] >= 0 && area[1] >= 0 && area[2] >= 1 && area[3] >= 1
		&& static_cast<long long>(area[0]) + area[2] <= header.width && static_cast<long long>(area[1]) + area[3] <= header.height;
	const int factor = Downsample();
	const int resultWidth = areaInside ? (area[2] + factor - 1) / factor : 0;
	const int resultHeight = areaInside ? (area[3] + factor - 1) / factor : 0;
	if (!areaInside) {
		ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "The area lies outside the file (%d x %d)", header.width, header.height);
		return false;
	}
	ImGui::Text("Result: %d x %d, pixel %.2f m", resultWidth, resultHeight, pixelSize * factor);
	if (resultWidth < 2 || resultHeight < 2 || resultWidth > dem::maxMapSize || resultHeight > dem::maxMapSize) {
		ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "The result must be 2 to %d on each side: choose a smaller area or a larger downsample", dem::maxMapSize);
		valid = false;
	}
	return valid;
}
