#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "MapProject.h"

//State of the project of the "Imported map" mode without the map itself: which map is shown (its version), whether it has unsaved changes,
//its file and name, and the "Unsaved changes" question: an action that would replace the project (open, load, receive, quit) runs at once
//when nothing would be lost, otherwise it waits for the answer (Save first, Discard, Cancel). No OpenGL, no UI: the mode runs what this returns
class MapProjectSession
{
public:
	//Something that replaces the project
	enum class ActionKind { OPEN, LOAD, RECEIVE, QUIT };
	struct Action {
		ActionKind kind = ActionKind::OPEN;
		std::filesystem::path path;						//OPEN, LOAD
		std::optional<mapproject::Project> received;	//RECEIVE
	};

	//Grows with every map shown: a load, an edit or a save started for an older version is dropped (or does not name the project)
	uint64_t MapVersion() const { return mapVersion; }
	void NewMapVersion() { mapVersion++; }

	//The project has changes that are not saved (only a shown map can have them)
	bool Dirty() const { return dirty; }
	bool HasUnsavedChanges(bool hasMap) const { return dirty && hasMap; }
	void MarkDirty() { dirty = true; }

	//File of the project; empty = not saved yet
	const std::filesystem::path& Path() const { return path; }
	//"Untitled" or the file name, for the UI
	std::string Name() const;
	//File name offered by Save as for a project not saved yet (no extension)
	const std::string& SuggestedName() const { return suggestedName; }
	//The project is this file, saved (opened or saved under it)
	void SetFile(const std::filesystem::path& file);
	//A new project without a file, named after what it holds; changed = it has to be saved (a received map) or not (a loaded file)
	//@param name - suggested file name (SuggestedNameOf)
	void SetUnsaved(const std::string& name, bool changed);
	//File name from the source of a map: "TerrainGen map at (12, -40)" -> "terraingen_map_at_12_-40"; "map" if nothing is left
	static std::string SuggestedNameOf(const std::string& source);

	//An action that would replace the project
	//@param hasMap - a map is shown (without one nothing can be lost)
	//@return the action to run now; none = the question is asked (a newer request replaces one still waiting)
	std::optional<Action> Request(Action action, bool hasMap);
	//true once after Request asked the question (the UI opens it)
	bool TakeOpenQuestion();
	//The action waiting for the answer; none while no question is open
	const std::optional<Action>& Pending() const { return pending; }
	//Why the save asked for by the question did not happen, shown when the question is asked again
	const std::string& QuestionError() const { return questionError; }

	//Answers: Discard returns the waiting action to run, Cancel drops it, Save keeps it until the save ends
	std::optional<Action> Discard();
	void Cancel();
	void SaveFirst();
	//The save asked for by Save did not start: with a reason (busy, the dialog failed) the question comes back with it, without one
	//(the file dialog was cancelled) the action is dropped too
	void SaveNotStarted(const std::string& reason);
	//A save ended
	//@param version - MapVersion when it started: another map shown since is a different project, still not saved
	//@param status - shown with the question again when the save failed
	//@return the action the save was asked for, to request again (it runs now, the project being saved)
	std::optional<Action> SaveFinished(bool ok, const std::filesystem::path& file, uint64_t version, const std::string& status);
	//A save asked for by the question is running or about to start
	bool SavingForQuestion() const { return afterSave.has_value(); }
	//Closing the window again while that save runs: it closes the window when it is done anyway
	bool QuitAfterSave() const { return afterSave && afterSave->kind == ActionKind::QUIT; }

	//The window may close (QUIT ran); TakeQuit returns it once
	void ApproveQuit() { quitApproved = true; }
	bool TakeQuit();
	//A received map was installed (the app shows the mode); TakeReceived returns it once
	void MarkReceived() { receivedInstalled = true; }
	bool TakeReceived();

private:
	uint64_t mapVersion = 0;
	bool dirty = false;
	std::filesystem::path path;
	std::string suggestedName = "map";
	std::optional<Action> pending;		//waiting for the answer to the question
	std::optional<Action> afterSave;	//runs when the save started by the question succeeds
	bool openQuestion = false;
	std::string questionError;
	bool quitApproved = false;
	bool receivedInstalled = false;
};
