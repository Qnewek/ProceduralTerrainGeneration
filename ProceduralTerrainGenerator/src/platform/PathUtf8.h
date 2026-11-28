#pragma once

#include <filesystem>
#include <string>
#include <string_view>

//Paths as UTF-8 text for the UI and for JSON (ImGui and the files take UTF-8, std::filesystem::path::string() is the local code page
//on Windows and throws on characters outside it)
namespace platform {
	//UTF-8 text of the whole path
	inline std::string ToUtf8(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}
	//UTF-8 text of the file name with / without its extension
	inline std::string FileNameUtf8(const std::filesystem::path& path) { return ToUtf8(path.filename()); }
	inline std::string StemUtf8(const std::filesystem::path& path) { return ToUtf8(path.stem()); }
	//Path from UTF-8 text (the inverse of ToUtf8)
	inline std::filesystem::path FromUtf8(std::string_view text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}
}
