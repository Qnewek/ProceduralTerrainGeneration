#include "MaterialSets.h"
#include "ModelSets.h"
#include "ResourceDir.h"
#include "VegetationCheck.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {
	void PrintUsage()
	{
		std::cout << "Usage: ptg_veg_tools <tool>\n"
			<< "  --vegetation-preview [folder]      Save model LOD and impostor contact sheets (default folder: vegetation_preview)\n"
			<< "  --vegetation-bench [density] [eye] [screenshot] [view] [sun]\n"
			<< "                                     Benchmark infinite forest rendering\n"
			<< "  --model-set <id>, --texture-set <id>   Sets to load instead of the default ones (anywhere after the tool)\n";
	}

	//Takes --model-set and --texture-set out of the arguments; the rest keep their order
	//@return false if an option has no value
	bool TakeSetOptions(std::vector<char*>& args, ToolSets& sets)
	{
		for (size_t i = 1; i < args.size();) {
			const bool models = std::strcmp(args[i], "--model-set") == 0, textures = std::strcmp(args[i], "--texture-set") == 0;
			if (!models && !textures) {
				i++;
				continue;
			}
			if (i + 1 >= args.size()) {
				std::cerr << "[ERROR] " << args[i] << " needs a set id\n";
				return false;
			}
			(models ? sets.models : sets.textures) = args[i + 1];
			args.erase(args.begin() + static_cast<std::ptrdiff_t>(i), args.begin() + static_cast<std::ptrdiff_t>(i) + 2);
		}
		return true;
	}

	//The sets must exist: Initialize would fall back to the default set without saying so in the result
	bool SetsExist(const ToolSets& sets)
	{
		const std::vector<std::string> models = modelsets::ListSets("res/vegetation"), textures = materialsets::ListSets("res/textures");
		if (std::find(models.begin(), models.end(), sets.models) == models.end()) {
			std::cerr << "[ERROR] No model set \"" << sets.models << "\" in res/vegetation\n";
			return false;
		}
		if (std::find(textures.begin(), textures.end(), sets.textures) == textures.end()) {
			std::cerr << "[ERROR] No texture set \"" << sets.textures << "\" in res/textures\n";
			return false;
		}
		return true;
	}
}

//ptg_veg_tools: the vegetation preview and benchmark (VegetationCheck.h), in hidden windows
int main(int argc, char* argv[])
{
	try {
		ToolSets sets;
		std::vector<char*> args(argv, argv + argc);
		if (!TakeSetOptions(args, sets)) {
			return 1;
		}
		argc = static_cast<int>(args.size());
		argv = args.data();
		if (argc < 2 || std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0) {
			PrintUsage();
			return argc < 2 ? 1 : 0;
		}
		//Paths given on the command line are relative to the directory the tool was started in, not to res/
		if (std::strcmp(argv[1], "--vegetation-preview") == 0) {
			const std::string folder = argc > 2 ? std::filesystem::absolute(argv[2]).string() : "vegetation_preview";
			if (!platform::EnterResourceDir(argv[0])) {
				return -1;
			}
			if (!SetsExist(sets)) {
				return 1;
			}
			return RunVegetationPreview(folder, sets);
		}
		if (std::strcmp(argv[1], "--vegetation-bench") == 0) {
			const float density = argc > 2 ? static_cast<float>(std::atof(argv[2])) : 1.0f;
			const float eye = argc > 3 ? static_cast<float>(std::atof(argv[3])) : 30.0f;
			std::string screenshot;
			if (argc > 4 && argv[4][0] != '\0') {
				screenshot = std::strcmp(argv[4], "-") == 0 ? "-" : std::filesystem::absolute(argv[4]).string();
			}
			const float view = argc > 5 ? static_cast<float>(std::atof(argv[5])) : 0.0f;
			const float sun = argc > 6 ? static_cast<float>(std::atof(argv[6])) : 0.0f;
			if (!platform::EnterResourceDir(argv[0])) {
				return -1;
			}
			if (!SetsExist(sets)) {
				return 1;
			}
			return RunVegetationBench(density, eye, screenshot, view, sun, sets);
		}
		std::cerr << "[ERROR] Unknown option: " << argv[1] << "\n";
		PrintUsage();
		return 1;
	}
	catch (const std::exception& e) {
		std::cerr << "[FATAL] Unhandled exception: " << e.what() << std::endl;
		return -1;
	}
}
