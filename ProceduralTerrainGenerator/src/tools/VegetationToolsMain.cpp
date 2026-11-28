#include "ResourceDir.h"
#include "VegetationCheck.h"

#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

namespace {
	void PrintUsage()
	{
		std::cout << "Usage: ptg_veg_tools <tool>\n"
			<< "  --vegetation-preview [folder]      Save model LOD and impostor contact sheets (default folder: vegetation_preview)\n"
			<< "  --vegetation-bench [density] [eye] [screenshot] [view] [sun]\n"
			<< "                                     Benchmark infinite forest rendering\n";
	}
}

//ptg_veg_tools: the vegetation preview and benchmark (VegetationCheck.h), in hidden windows
int main(int argc, char* argv[])
{
	try {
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
			return RunVegetationPreview(folder);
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
			return RunVegetationBench(density, eye, screenshot, view, sun);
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
