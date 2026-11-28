#include "doctest/doctest.h"

#include "MapProjectSession.h"

namespace {
	MapProjectSession::Action Open(const char* file)
	{
		MapProjectSession::Action action;
		action.kind = MapProjectSession::ActionKind::OPEN;
		action.path = file;
		return action;
	}
	MapProjectSession::Action Quit()
	{
		MapProjectSession::Action action;
		action.kind = MapProjectSession::ActionKind::QUIT;
		return action;
	}
}

TEST_CASE("MapProjectSession: nothing unsaved runs an action at once")
{
	MapProjectSession session;
	const std::optional<MapProjectSession::Action> now = session.Request(Open("a.ptgmap"), true);
	REQUIRE(now);
	CHECK(now->path == "a.ptgmap");
	CHECK_FALSE(session.TakeOpenQuestion());
	CHECK_FALSE(session.Pending());
}

TEST_CASE("MapProjectSession: changes without a map are not asked about")
{
	MapProjectSession session;
	session.MarkDirty();
	CHECK_FALSE(session.HasUnsavedChanges(false));
	CHECK(session.Request(Open("a.ptgmap"), false));
}

TEST_CASE("MapProjectSession: unsaved changes ask first, a newer request replaces the waiting one")
{
	MapProjectSession session;
	session.MarkDirty();
	CHECK_FALSE(session.Request(Open("a.ptgmap"), true));
	CHECK(session.TakeOpenQuestion());
	CHECK_FALSE(session.TakeOpenQuestion());
	CHECK_FALSE(session.Request(Open("b.ptgmap"), true));
	REQUIRE(session.Pending());
	CHECK(session.Pending()->path == "b.ptgmap");

	SUBCASE("Discard runs it") {
		const std::optional<MapProjectSession::Action> now = session.Discard();
		REQUIRE(now);
		CHECK(now->path == "b.ptgmap");
		CHECK_FALSE(session.Pending());
	}
	SUBCASE("Cancel drops it") {
		session.Cancel();
		CHECK_FALSE(session.Pending());
		CHECK(session.Dirty());
	}
}

TEST_CASE("MapProjectSession: Save first runs the action after a successful save")
{
	MapProjectSession session;
	session.MarkDirty();
	session.Request(Open("other.ptgmap"), true);
	session.SaveFirst();
	CHECK(session.SavingForQuestion());
	CHECK_FALSE(session.Pending());
	const std::optional<MapProjectSession::Action> next = session.SaveFinished(true, "projects/mine.ptgmap", session.MapVersion(), "");
	REQUIRE(next);
	CHECK(next->path == "other.ptgmap");
	CHECK_FALSE(session.Dirty());
	CHECK(session.Path() == "projects/mine.ptgmap");
	CHECK(session.Name() == "mine.ptgmap");
	CHECK(session.SuggestedName() == "mine");
	CHECK_FALSE(session.SavingForQuestion());
	//Saved now, so requesting it again runs it
	CHECK(session.Request(*next, true));
}

TEST_CASE("MapProjectSession: a failed save asks again with the reason and keeps the changes")
{
	MapProjectSession session;
	session.MarkDirty();
	session.Request(Quit(), true);
	session.SaveFirst();
	CHECK(session.QuitAfterSave());
	CHECK_FALSE(session.SaveFinished(false, "x.ptgmap", session.MapVersion(), "Could not save x.ptgmap: disk full"));
	CHECK(session.TakeOpenQuestion());
	REQUIRE(session.Pending());
	CHECK(session.Pending()->kind == MapProjectSession::ActionKind::QUIT);
	CHECK(session.QuestionError() == "Could not save x.ptgmap: disk full");
	CHECK(session.Dirty());
	CHECK(session.Path().empty());
	//Discard clears the reason
	session.Discard();
	CHECK(session.QuestionError().empty());
}

TEST_CASE("MapProjectSession: a save that did not start")
{
	MapProjectSession session;
	session.MarkDirty();
	session.Request(Open("a.ptgmap"), true);
	//The UI opens the question before Save can be pressed
	CHECK(session.TakeOpenQuestion());
	session.SaveFirst();
	SUBCASE("with a reason asks again") {
		session.SaveNotStarted("Wait for the current save or load to finish");
		CHECK(session.TakeOpenQuestion());
		CHECK(session.Pending());
		CHECK(session.QuestionError() == "Wait for the current save or load to finish");
	}
	SUBCASE("cancelled file dialog drops the action") {
		session.SaveNotStarted("");
		CHECK_FALSE(session.TakeOpenQuestion());
		CHECK_FALSE(session.Pending());
	}
	CHECK_FALSE(session.SavingForQuestion());
}

TEST_CASE("MapProjectSession: a save of an older map does not name the project")
{
	MapProjectSession session;
	session.MarkDirty();
	const uint64_t started = session.MapVersion();
	session.NewMapVersion();
	session.MarkDirty();
	CHECK_FALSE(session.SaveFinished(true, "old.ptgmap", started, ""));
	CHECK(session.Path().empty());
	CHECK(session.Dirty());
}

TEST_CASE("MapProjectSession: quit and received are taken once")
{
	MapProjectSession session;
	CHECK_FALSE(session.TakeQuit());
	session.ApproveQuit();
	CHECK(session.TakeQuit());
	CHECK_FALSE(session.TakeQuit());
	session.MarkReceived();
	CHECK(session.TakeReceived());
	CHECK_FALSE(session.TakeReceived());
}

TEST_CASE("MapProjectSession: names of new projects")
{
	CHECK(MapProjectSession::SuggestedNameOf("TerrainGen map at (12, -40)") == "terraingen_map_at_12_-40");
	CHECK(MapProjectSession::SuggestedNameOf("  ...  ") == "map");
	CHECK(MapProjectSession::SuggestedNameOf("") == "map");
	MapProjectSession session;
	CHECK(session.Name() == "Untitled");
	session.SetFile("p/a.ptgmap");
	session.SetUnsaved("received", true);
	CHECK(session.Path().empty());
	CHECK(session.SuggestedName() == "received");
	CHECK(session.Dirty());
	session.SetUnsaved("", false);
	CHECK(session.SuggestedName() == "map");
	CHECK_FALSE(session.Dirty());
}

TEST_CASE("MapProjectSession: SaveFinished outside a question does not open the question")
{
	MapProjectSession session;
	session.SetFile("projects/one.ptgmap");
	session.MarkDirty();

	SUBCASE("failure keeps dirty and previous path") {
		CHECK_FALSE(session.SaveFinished(false, "projects/two.ptgmap", session.MapVersion(), "disk full"));
		CHECK_FALSE(session.TakeOpenQuestion());
		CHECK(session.QuestionError().empty());
		CHECK(session.Dirty());
		CHECK(session.Path() == "projects/one.ptgmap");
	}
	SUBCASE("success updates file and clears dirty") {
		CHECK_FALSE(session.SaveFinished(true, "projects/two.ptgmap", session.MapVersion(), ""));
		CHECK_FALSE(session.TakeOpenQuestion());
		CHECK_FALSE(session.Dirty());
		CHECK(session.Path() == "projects/two.ptgmap");
		CHECK(session.Name() == "two.ptgmap");
	}
}

TEST_CASE("MapProjectSession: receive action keeps its project payload")
{
	auto receive = [](const char* source) {
		MapProjectSession::Action action;
		action.kind = MapProjectSession::ActionKind::RECEIVE;
		action.received.emplace();
		action.received->source = source;
		return action;
	};

	MapProjectSession clean;
	const std::optional<MapProjectSession::Action> immediate = clean.Request(receive("TerrainGen"), true);
	REQUIRE(immediate);
	REQUIRE(immediate->received);
	CHECK(immediate->received->source == "TerrainGen");

	MapProjectSession dirty;
	dirty.MarkDirty();
	CHECK_FALSE(dirty.Request(receive("Noise heightmap"), true));
	REQUIRE(dirty.Pending());
	CHECK(dirty.Pending()->kind == MapProjectSession::ActionKind::RECEIVE);
	const std::optional<MapProjectSession::Action> discarded = dirty.Discard();
	REQUIRE(discarded);
	REQUIRE(discarded->received);
	CHECK(discarded->received->source == "Noise heightmap");
}
