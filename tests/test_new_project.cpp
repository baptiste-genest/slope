// Checks when slope proposes to create a deck, the deck that it writes, and the command that opens it again.
#include "slope.h"
#include "slides/deck/DeckLoader.h"
#include "slides/ui/NewProject.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace slope;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

int main()
{
#ifdef __linux__
    setenv("DISPLAY", ":0", 0);
#endif
    const fs::path dir = fs::temp_directory_path() / "slope new project test";
    fs::remove_all(dir);
    const std::string folder = (dir / "talk").string();

    CHECK(NewProject::needed({"demo"}, "deck.yaml"));
    CHECK(NewProject::needed({"demo", "--project_path", folder}, "deck.yaml"));
    CHECK(NewProject::needed({"demo", "--project_path", folder, "--resolution", "800x600"}, "deck.yaml"));
    // an output has no window, and parseCLI reports a wrong option
    CHECK(!NewProject::needed({"demo", "--project_path", folder, "--shot", "0"}, "deck.yaml"));
    CHECK(!NewProject::needed({"demo", "--export"}, "deck.yaml"));
    CHECK(!NewProject::needed({"demo", "--typo"}, "deck.yaml"));
    CHECK(!NewProject::needed({"demo", "--project_path"}, "deck.yaml"));

    CHECK(NewProject::create(folder, "deck.yaml").empty());
    CHECK(!NewProject::needed({"demo", "--project_path", folder}, "deck.yaml"));

    // the first deck loads
    polyscope::init("openGL_mock");
    fs::create_directories(dir / "cache");
    Options::ProjectDataPath = Options::ProjectViewsPath = folder + "/";
    Options::CachePath = normalizedDir(dir / "cache");
    DeckLoader deck;
    deck.init("deck.yaml");

    // a deck that exists is kept
    std::ofstream(fs::path(folder) / "deck.yaml") << "slides: []";
    CHECK(NewProject::create(folder, "deck.yaml").empty());
    CHECK(fs::file_size(fs::path(folder) / "deck.yaml") == 10);

    // a file where the folder should be
    std::ofstream(dir / "file") << "";
    CHECK(!NewProject::create(dir / "file", "deck.yaml").empty());

    using Args = NewProject::Args;
    CHECK((NewProject::withFolder({"demo"}, "a") == Args{"demo", "--project_path", "a"}));
    CHECK((NewProject::withFolder({"demo", "--project_path", "a", "--rehearse"}, "b") == Args{"demo", "--project_path", "b", "--rehearse"}));
    CHECK(NewProject::command({"demo", "--project_path", "/a"}) == "demo --project_path /a");
#ifndef _WIN32
    CHECK(NewProject::command({"/x/../demo", "--project_path", "/my talk"}) == "/demo --project_path '/my talk'");
#endif
    NewProject::setLauncher({"python", "talk.py"});
    CHECK(NewProject::command({"talk.py", "--project_path", "/a"}) == "python talk.py --project_path /a");
    NewProject::setLauncher({});
    CHECK(NewProject::command({"-c"}).empty());

    fs::remove_all(dir);
    if (failures == 0)
        std::cout << "new project : all checks passed" << std::endl;
    return failures ? 1 : 0;
}
