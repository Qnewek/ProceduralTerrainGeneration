#include "MapProjectSession.h"

#include <cctype>
#include <utility>

namespace {
	std::string Utf8(const std::filesystem::path& p)
	{
		const std::u8string text = p.u8string();
		return std::string(text.begin(), text.end());
	}
}

std::string MapProjectSession::Name() const
{
	return path.empty() ? std::string("Untitled") : Utf8(path.filename());
}

void MapProjectSession::SetFile(const std::filesystem::path& file)
{
	path = file;
	suggestedName = Utf8(file.stem());
	dirty = false;
}

void MapProjectSession::SetUnsaved(const std::string& name, bool changed)
{
	path.clear();
	suggestedName = name.empty() ? std::string("map") : name;
	dirty = changed;
}

std::string MapProjectSession::SuggestedNameOf(const std::string& source)
{
	std::string name;
	for (char c : source) {
		const unsigned char u = static_cast<unsigned char>(c);
		if (std::isalnum(u) || c == '-') {
			name += static_cast<char>(std::tolower(u));
		}
		else if (!name.empty() && name.back() != '_') {
			name += '_';
		}
	}
	while (!name.empty() && name.back() == '_') {
		name.pop_back();
	}
	return name.empty() ? std::string("map") : name;
}

std::optional<MapProjectSession::Action> MapProjectSession::Request(Action action, bool hasMap)
{
	if (!HasUnsavedChanges(hasMap)) {
		return action;
	}
	pending = std::move(action);
	openQuestion = true;
	return std::nullopt;
}

bool MapProjectSession::TakeOpenQuestion()
{
	return std::exchange(openQuestion, false);
}

std::optional<MapProjectSession::Action> MapProjectSession::Discard()
{
	questionError.clear();
	return std::exchange(pending, std::nullopt);
}

void MapProjectSession::Cancel()
{
	pending.reset();
	questionError.clear();
}

void MapProjectSession::SaveFirst()
{
	afterSave = std::exchange(pending, std::nullopt);
	questionError.clear();
}

void MapProjectSession::SaveNotStarted(const std::string& reason)
{
	if (!reason.empty() && afterSave) {
		pending = std::move(afterSave);
		questionError = reason;
		openQuestion = true;
	}
	afterSave.reset();
}

std::optional<MapProjectSession::Action> MapProjectSession::SaveFinished(bool ok, const std::filesystem::path& file, uint64_t version, const std::string& status)
{
	if (!ok) {
		//The project keeps its changes and its previous file; what the save was for does not happen (it would lose the changes)
		if (afterSave) {
			pending = std::exchange(afterSave, std::nullopt);
			questionError = status;
			openQuestion = true;
		}
		return std::nullopt;
	}
	if (version == mapVersion) {
		SetFile(file);
	}
	return std::exchange(afterSave, std::nullopt);
}

bool MapProjectSession::TakeQuit()
{
	return std::exchange(quitApproved, false);
}

bool MapProjectSession::TakeReceived()
{
	return std::exchange(receivedInstalled, false);
}
