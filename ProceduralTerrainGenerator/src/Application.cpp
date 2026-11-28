#include "TerrainGenApp.h"
#include "ResourceDir.h"

#include <cstring>
#include <exception>
#include <iostream>
#include <memory>

namespace {
	void PrintUsage(const char* program)
	{
		std::cout << "Usage: " << (program ? program : "ProceduralTerrainGenerator") << " [--help]\n"
			<< "  --help, -h    Show this help message and exit\n"
			<< "Checks and benchmarks are separate programs next to this one:\n"
			<< "  ptg_gpu_check [--no-timings]       Compute shader, erosion and brush verification\n"
			<< "  ptg_veg_tools --vegetation-preview [folder] | --vegetation-bench [density] [eye] [screenshot] [view] [sun]\n";
	}
}

int main(int argc, char* argv[])
{
	try {
		if (argc > 1) {
			const bool help = std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0;
			if (!help) {
				std::cerr << "[ERROR] Unknown option: " << argv[1] << "\n";
			}
			PrintUsage(argv[0]);
			return help ? 0 : 1;
		}

		//Shaders and textures are loaded from res/: next to the exe, in the working directory or in the source folder
		if (!platform::EnterResourceDir(argv[0])) {
			return -1;
		}

		auto app = std::make_unique<TerrainGenApp>();
		if (!app->Initialize()) {
			std::cout << "[ERROR] Application initialization failed" << std::endl;
			return -1;
		}
		app->Start();
		return 0;
	}
	catch (const std::exception& e) {
		std::cerr << "[FATAL] Unhandled exception: " << e.what() << std::endl;
		return -1;
	}
	catch (...) {
		std::cerr << "[FATAL] Unhandled unknown exception" << std::endl;
		return -1;
	}
}
