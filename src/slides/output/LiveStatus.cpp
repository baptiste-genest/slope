#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include <fstream>
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

// An agent working next to the author reads which slide is shown, and the reload errors.
// It never drives the window.
namespace {
std::filesystem::path liveFile() {
    return std::filesystem::path(slope::Options::CachePath) / "live.json";
}
} // namespace

void slope::output::liveStatus(const Slideshow& show) {
#ifndef __EMSCRIPTEN__
    static TimeStamp last_check = Time::now();
    static std::string written;
    if (!written.empty() && TimeFrom(last_check) < 0.25)
        return;
    last_check = Time::now();
    const int i = show.currentSlide();
    // pid tells a live window from a file left by one that crashed
    std::string json = "{\n  \"pid\": " + std::to_string(getpid()) + ",\n  \"slide\": " + std::to_string(i) +
                       ",\n  \"number\": " + std::to_string(show.slideNumber(i)) + ",\n  \"title\": " + jsonString(show.slideTitle(i)) +
                       ",\n  \"slide_count\": " + std::to_string(show.slideCount()) + slidesAndErrorsJson(show) + "}\n";
    if (json == written)
        return;
    // renamed into place, so a reader never sees half a file
    std::error_code ec;
    std::filesystem::create_directories(liveFile().parent_path(), ec);
    const auto tmp = std::filesystem::path(liveFile()) += ".tmp";
    std::ofstream(tmp) << json;
    std::filesystem::rename(tmp, liveFile(), ec);
    written = json;
#endif
}

void slope::output::endLiveStatus() {
    std::error_code ec;
    std::filesystem::remove(liveFile(), ec);
}
