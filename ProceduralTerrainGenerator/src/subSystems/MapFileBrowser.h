#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "glm/glm.hpp"

#include "GeoReference.h"
#include "HeightmapImport.h"

//The Load tab of the "Imported map" mode: the folder and its height map files, the chosen file with its header, and the options
//it is loaded with (value range of a file without units, pixel size, area, downsample, coordinate system). Loading itself, and
//the question about unsaved changes before it, belong to the mode
class MapFileBrowser
{
public:
	//What the tab asks the mode to do
	enum class Request {
		NONE,
		LOAD,		//the Load button: load Selected() (after the question about unsaved changes)
		RELOAD,		//the value range of the loaded, unedited file changed: read it again at once, the project stays
	};
	//How a file is loaded with the options of the tab
	struct LoadOptions {
		heightmap::ImportOptions import;
		bool custom = false;		//"Custom (metres)": the values are metres
		float rangeMetresPerUnit = 0.0f;	//metres of height 1 of the chosen value range (0 with custom)
		double pixelMetres = 1.0;	//one pixel of the result, after downsampling
	};

	//The content of the tab
	//@param busy - a load or a save runs: browsing and the options are disabled
	//@param loadedPath - file of the map shown; changing the value range of that file reads it again unless edited
	//@param edited - the map shown has edits a reload would replace
	Request ImGuiDraw(bool busy, const std::filesystem::path& loadedPath, bool edited);
	//The options for loading path: area, downsample and system only when it is the chosen file
	LoadOptions OptionsFor(const std::filesystem::path& path) const;
	const std::filesystem::path& Selected() const { return selected; }
	//Shown under the Load button (empty = none)
	void SetError(std::string text) { error = std::move(text); }

private:
	std::filesystem::path Folder() const;
	void RefreshFiles();
	//Lets the user pick a file in the system dialog and selects it
	void BrowseForFile();
	//Reads the header of the chosen file and sets the load options to it
	void Select(const std::filesystem::path& path);
	//Options of the selected file; @return false when they cannot be loaded
	bool OptionsImGui(const std::filesystem::path& loadedPath, bool edited, Request& request);
	//Selected file has no units (PNG, R16): its value range is chosen here
	bool NeedsRange() const { return inspected && !header.info.metres; }
	int Downsample() const { return 1 << downsampleIndex; }

	char folder[260] = "exports";
	std::vector<std::filesystem::path> files;
	std::filesystem::path selected;
	bool listed = false;
	//Header of the selected file
	heightmap::FileHeader header;
	bool inspected = false;
	glm::dvec2 filePixelMetres{ 1.0 };	//from the file, before the user changes it
	//Load options of the selected file
	int selectedRange = 0;		//index in the value range list shown in the UI
	float customLowest = 0.0f, customHighest = 1000.0f;	//metres, "Custom (metres)" range
	float pixelSize = 1.0f;		//metres, one pixel of the file
	int area[4] = { 0, 0, 0, 0 };	//x, y, width, height in pixels of the file
	int downsampleIndex = 0;	//index in 1, 2, 4, 8
	int chosenEpsg = geo::degreesEpsg;	//system of a file whose coordinates name none
	std::string error;
};
