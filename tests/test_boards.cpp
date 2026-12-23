// Checks that a plot, a scatter and a legend use the board declared above them when several boards have the same name.
#include "slope.h"
#include "slides/deck/DeckLoader.h"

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

template <class T>
static std::shared_ptr<T> find(SlideManager& show, int slide)
{
    for (const auto& [ptr, sis] : show.getSlide(slide))
        if (auto p = std::dynamic_pointer_cast<T>(ptr))
            return p;
    return nullptr;
}

static void testCpp()
{
    const std::vector<vec2> points = {vec2(0, 0), vec2(1, 1)};
    // a plot can be declared before its board
    auto early = Scatter::Add("early", "fig", points);
    auto first = Board::Add("fig", vec2(0, 1), vec2(0, 1), 900, 600);
    auto on_first = Scatter::Add("a", "fig", points);
    auto legend = Legend::Add("fig");
    CHECK(early->owner() == first);
    auto second = Board::Add("fig", vec2(0, 5), vec2(0, 5), 400, 300);
    auto on_second = Scatter::Add("b", "fig", points);
    auto given = Plot::Add("c", first, points);
    CHECK(on_first->owner() == first);
    CHECK(legend->owner() == first);
    CHECK(on_second->owner() == second);
    CHECK(given->owner() == first);
}

static void checkSlide(SlideManager& show, int slide)
{
    const auto board = find<Board>(show, slide);
    CHECK(board);
    CHECK(find<Scatter>(show, slide)->owner() == board);
    CHECK(find<Plot>(show, slide)->owner() == board);
    CHECK(find<Legend>(show, slide)->owner() == board);
}

static void testDeck()
{
    const fs::path dir = fs::temp_directory_path() / "slope_boards_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "cache");
    Options::ProjectDataPath = Options::ProjectViewsPath = dir.string() + "/";
    Options::CachePath = normalizedDir(dir / "cache");
    auto frame = [](const std::string& max, bool curves) {
        return "  - frame:\n      - board: error\n        xrange: [0, " + max + "]\n" +
               (curves ? "      - scatter: s\n        points: [[0, 0]]\n"
                         "      - plot: p\n        points: [[0, 0], [1, 1]]\n"
                         "      - legend: error\n"
                       : "");
    };
    DeckLoader deck;
    auto build = [&](SlideManager& show, const std::string& frames) {
        std::ofstream(dir / "deck.yaml") << "slides:\n" + frames;
        deck.init(dir / "deck.yaml");
        deck.build(show);
    };
    SlideManager show;
    build(show, frame("10", true) + frame("20", true));
    checkSlide(show, 0);
    checkSlide(show, 1);
    CHECK(find<Board>(show, 0) != find<Board>(show, 1));

    // curves added later to the first board
    SlideManager before, after;
    build(before, frame("10", false) + frame("20", true));
    checkSlide(before, 1);
    build(after, frame("10", true) + frame("20", true));
    checkSlide(after, 0);
    checkSlide(after, 1);
    fs::remove_all(dir);
}

int main()
{
    polyscope::init("openGL_mock");
    testCpp();
    testDeck();
    if (failures == 0)
        std::cout << "boards : all checks passed" << std::endl;
    return failures ? 1 : 0;
}
