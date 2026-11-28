#pragma once

#include <filesystem>
#include <optional>

namespace platform {
	//Folder of the running executable, from the operating system (argv0 only if it cannot tell)
	//@param argv0 - argv[0] of main
	std::filesystem::path ExecutableDir(const char* argv0);

	//Where res/ (shaders, textures, models) is found, in this order: next to the executable (an installed copy, install()),
	//the working directory, then fallback (the source folder the build was configured from, PTG_RESOURCE_DIR)
	//@param exeDir, workingDir, fallback - candidate folders; an empty path is skipped
	//@return the first folder holding a res/ directory, nothing if none does
	std::optional<std::filesystem::path> FindResourceDir(const std::filesystem::path& exeDir, const std::filesystem::path& workingDir,
		const std::filesystem::path& fallback);

	//Makes the folder FindResourceDir chooses the working directory, so res/... paths resolve; prints an error if there is none
	//@param argv0 - argv[0] of main
	//@return false if no folder holds res/
	bool EnterResourceDir(const char* argv0);
}
