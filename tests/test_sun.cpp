// Checks the shared settings of the suns, the direction stored as a param,
// and the transition between two suns.
#include "slope.h"
#include "slides/deck/DeckLoader.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>
#include <thread>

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

#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-6)

static fs::path dir;
static DeckLoader deck;

static void build(SlideManager& show, const std::string& body)
{
    std::ofstream(dir / "deck.yaml") << body;
    deck.init(dir / "deck.yaml");
    deck.build(show);
}

static std::string buildError(const std::string& body)
{
    try {
        SlideManager show;
        build(show, body);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

int main()
{
    dir = fs::temp_directory_path() / "slope_sun_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "cache");
    Options::ProjectDataPath = dir.string() + "/";
    Options::ProjectViewsPath = dir.string() + "/";
    Options::CachePath = normalizedDir(dir / "cache");

    {
        SlideManager show;
        build(show, R"(
config:
  sun: {softness: 0.3, darkness: 0.4, floor: -1, floor_up: [1, 0, 0]}
slides:
  - frame:
      - title: none
  - frame:
      - sun: morning
        from: [3, 0, 0]
  - frame:
      - title: kept
  - frame:
      - sun: [0, 0, 2]
        softness: 2
        floor: none
        fly: 2
        only_here
      - step
      - title: same frame
  - frame:
      - title: back to morning
  - frame:
      - sun: none
        only_here   # a comment
  - frame:
      - title: back again
  - frame:
      - sun: [0, 1, 0]
        floor: 2
        floor_up: [0, 3, 0]
  - frame:
      - sun: none
  - frame:
      - title: still off
)");
        auto at = [&](int i) { return show.getSlide(i).shadows(); };
        CHECK(!show.getSlide(0).sun);
        CHECK_NEAR(at(0).darkness, 0);

        // the settings come from the config, and the direction is a param
        CHECK_NEAR(at(1).softness, 0.3);
        CHECK_NEAR(at(1).darkness, 0.4);
        CHECK_NEAR(at(1).floor, -1);
        CHECK((at(1).up - vec(1, 0, 0)).norm() < 1e-6);
        CHECK_NEAR(at(1).floor_darkness, 0.4);
        CHECK(Params::components("morning") == 3);
        CHECK((at(1).from - vec(1, 0, 0)).norm() < 1e-6);
        CHECK((at(2).from - vec(1, 0, 0)).norm() < 1e-6);

        // only_here applies to the frame and its steps, but not to the next frame
        for (int i : {3, 4}) {
            CHECK((at(i).from - vec(0, 0, 1)).norm() < 1e-6);
            CHECK_NEAR(at(i).softness, 2);
            CHECK_NEAR(at(i).darkness, 0.4);
            CHECK_NEAR(at(i).floor_darkness, 0);
        }
        CHECK_NEAR(show.getSlide(3).sun->fly, 2);
        CHECK((at(5).from - vec(1, 0, 0)).norm() < 1e-6);
        CHECK_NEAR(at(5).softness, 0.3);
        CHECK_NEAR(at(6).darkness, 0);
        CHECK_NEAR(at(7).darkness, 0.4);

        CHECK_NEAR(at(8).floor, 2);
        CHECK((at(8).up - vec(0, 1, 0)).norm() < 1e-6);
        CHECK_NEAR(at(9).darkness, 0);
        CHECK_NEAR(at(10).darkness, 0);

        // a named sun uses the shared settings until one of its own is edited
        Params::write("morning", vec(0, 5, 0));
        CHECK((at(1).from - vec(0, 1, 0)).norm() < 1e-6);
        CHECK((at(5).from - vec(0, 1, 0)).norm() < 1e-6);
        Params::write("sun/darkness", scalar(0.9));
        CHECK_NEAR(at(1).darkness, 0.9);
        CHECK_NEAR(at(3).darkness, 0.9);
        Params::write("morning/darkness", scalar(0.2));
        CHECK_NEAR(at(1).darkness, 0.2);
        CHECK_NEAR(at(3).darkness, 0.9);
        Params::write("sun/darkness", scalar(0.5));
        Params::write("sun/softness", scalar(1));
        CHECK_NEAR(at(1).darkness, 0.2);
        CHECK_NEAR(at(1).softness, 1);
    }

    // without a config, there is no floor
    {
        SlideManager show;
        build(show, "slides:\n  - frame:\n      - sun: evening\n  - frame:\n      - sun: evening\n        floor: auto\n");
        const auto v = show.getSlide(0).shadows();
        CHECK_NEAR(v.darkness, 0.5);
        CHECK_NEAR(v.floor_darkness, 0);
        CHECK((v.up - CameraView::sceneUp()).norm() < 1e-6);
        CHECK_NEAR(show.getSlide(1).shadows().floor_darkness, 0.5);
        CHECK_NEAR(show.getSlide(1).shadows().auto_floor, 1);
    }

    // the sun of the config is used by every slide without another sun
    {
        SlideManager show;
        build(show, "config:\n  sun: noon\nslides:\n  - frame:\n      - title: a\n  - frame:\n      - sun: [1, 0, 0]\n        only_here: true\n"
                    "  - frame:\n      - title: b\n");
        CHECK(Params::components("noon") == 3);
        CHECK(show.getSlide(0).shadows().darkness > 0);
        CHECK((show.getSlide(1).shadows().from - vec(1, 0, 0)).norm() < 1e-6);
        CHECK((show.getSlide(2).shadows().from - show.getSlide(0).shadows().from).norm() < 1e-6);
        SlideManager without;
        build(without, "slides:\n  - frame:\n      - title: a\n");
        CHECK(!without.getSlide(0).sun);
    }

    // no_shadow applies to one object in one frame
    {
        polyscope::init("openGL_mock");
        SlideManager show;
        deck.registerObject("spot", Point::Add(vec(0, 0, 0), 0.1)->at(vec(1, 0, 0), 0.5));
        build(show, "slides:\n  - frame:\n      - object: spot\n        no_shadow\n      - point: [0, 0, 0]\n        id: ball\n"
                    "      - step\n      - set: spot\n        no_shadow: false\n      - set: ball\n        no_shadow\n"
                    "  - frame:\n      - object: spot\n");
        auto shadows = [&](int i) {
            std::vector<scalar> all;
            for (const auto& [p, sis] : show.getSlide(i))
                if (p->isPolyscopePrimitive())
                    all.push_back(sis.shadow);
            std::sort(all.begin(), all.end());
            return all;
        };
        CHECK((shadows(0) == std::vector<scalar>{0, 1}));
        CHECK((shadows(1) == std::vector<scalar>{0, 1}));
        CHECK((shadows(2) == std::vector<scalar>{1}));
        // the place and the opacity given in C++ are kept
        for (const auto& [p, sis] : show.getSlide(0))
            if (p->isPolyscopePrimitive() && sis.alpha < 1)
                CHECK(sis.shadow == 0 && sis.LocalToWorld.getMatrix()[3][0] == 1);
    }

    const std::string frame = "slides:\n  - frame:\n";
    CHECK(buildError("config:\n  sun: {blur: 1}\n" + frame + "      - title: a\n").find("unknown key \"blur\"") != std::string::npos);
    CHECK(buildError(frame + "      - sun: true\n").find("\"sun\" takes") != std::string::npos);
    CHECK(buildError(frame + "      - sun: [0, 0, 0]\n").find("not a direction") != std::string::npos);
    CHECK(buildError(frame + "      - sun: [0, 0, 1]\n        fly: fast\n").find("\"fly\"") != std::string::npos);
    CHECK(buildError(frame + "      - sun: none\n        only_here: 3\n").find("\"only_here\"") != std::string::npos);
    CHECK(buildError(frame + "      - point: [0, 0, 0]\n        no_shadow: 3\n").find("\"no_shadow\"") != std::string::npos);
    CHECK(buildError(frame + "      - sun: [0, 0, 1]\n        floor: false\n").empty());

    // likely mistakes give a warning
    {
        auto warning = [&](const std::string& body) {
            std::ostringstream log;
            auto before = spdlog::default_logger();
            spdlog::set_default_logger(std::make_shared<spdlog::logger>("t", std::make_shared<spdlog::sinks::ostream_sink_mt>(log)));
            buildError(body);
            spdlog::set_default_logger(before);
            return log.str();
        };
        CHECK(warning(frame + "      - sun: midnight\n      - step\n      - sun: midnihgt\n").find("\"midnight\"") != std::string::npos);
        CHECK(warning(frame + "      - sun: lamp1\n      - step\n      - sun: lamp2\n").find("new sun") == std::string::npos);
        CHECK(warning(frame + "      - sun: [0, 0, 1]\n        up: [0, 0, 1]\n").find("ignored key \"up\"") != std::string::npos);
    }

    // a sun without direction casts nothing
    CHECK_NEAR((Sun{.from = vec(NAN, 0, 1)}.cast().darkness), 0);
    CHECK_NEAR((Sun{.from = vec(0, 0, 0)}.cast().darkness), 0);

    // the clock does not advance while it is paused
    {
        const auto start = ShowClock::now();
        ShowClock::pause();
        const auto stopped = ShowClock::since(start);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        CHECK_NEAR(ShowClock::since(start), stopped);
        ShowClock::resume();
        CHECK(ShowClock::since(start) < stopped + 0.02);
    }

    // ── from one sun to the next ────────────────────────────────────────────
    Shadows::Values east, west, off;
    east.from = vec(1, 0, 0);
    west.from = vec(0, 0, 1);
    east.darkness = west.darkness = 0.5;

    // a flight follows the arc and can be longer than the transition
    auto v = Sun::Blend(east, west, 2, 1, 1);
    CHECK((v.from - vec(1, 0, 1).normalized()).norm() < 1e-6);
    CHECK_NEAR(v.darkness, 0.5);
    CHECK((Sun::Blend(east, west, 2, 2, 1).from - west.from).norm() < 1e-6);
    // opposite suns can use any arc
    west.from = vec(-1, 0, 0);
    CHECK_NEAR(Sun::Blend(east, west, 2, 1, 1).from.norm(), 1);
    CHECK((Sun::Blend(east, west, 2, 2, 1).from - west.from).norm() < 1e-6);

    // without a flight, the change of direction is never seen
    CHECK_NEAR(Sun::Blend(east, west, 0, 0.5, 0.5).darkness, 0);
    CHECK((Sun::Blend(east, west, 0, 0.4, 0.4).from - east.from).norm() < 1e-6);
    CHECK((Sun::Blend(east, west, 0, 0.6, 0.6).from - west.from).norm() < 1e-6);
    // the shadows do not fade when the sun is the same
    CHECK_NEAR(Sun::Blend(east, east, 0, 0.5, 0.5).darkness, 0.5);
    // a sun that fades out does not move
    CHECK((Sun::Blend(east, off, 0, 0.5, 0.5).from - east.from).norm() < 1e-6);
    CHECK_NEAR(Sun::Blend(east, off, 0, 0.5, 0.5).darkness, 0.25);

    // transition from a fixed floor to the automatic one
    Shadows::Values fixed, under;
    fixed.darkness = fixed.floor_darkness = under.darkness = under.floor_darkness = 0.5;
    fixed.floor = -2;
    under.auto_floor = 1;
    CHECK_NEAR(Sun::Blend(fixed, under, 0, 0.5, 0.25).floor, -2);
    CHECK_NEAR(Sun::Blend(fixed, under, 0, 0.5, 0.25).auto_floor, 0.25);

    if (failures == 0)
        std::cout << "sun : all checks passed" << std::endl;
    return failures ? 1 : 0;
}
