#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "polyscope/polyscope.h"
#include "polyscope/screenshot.h"
#include <algorithm>
#include <cstdio>
#include <fstream>

namespace {
// Draws slide n at each time, at half size side by side, into png.
void sheet(slope::Slideshow& show, int n, const std::vector<double>& times, const slope::path& png) {
    using namespace slope;
    if (n > 0)
        show.stills(n, [](int) { output::capture(path()); });
    show.beginChange(n);
    // at most three a row
    const int count = (int)times.size();
    const int cols = count <= 2 ? count : (count == 4 ? 2 : 3);
    const int rows = (count + cols - 1) / cols;
    int w = 0, h = 0;
    std::vector<unsigned char> out;
    for (int k = 0; k < count; k++) {
        const double dt = std::max(0., times[k]);
        // the clocks of the slide run from the change, as when it is presented
        show.at(dt, 1. / 30, true);
        char label[32];
        std::snprintf(label, sizeof(label), "t = %.2f s", dt);
        show.setLabel(label);
        const std::vector<unsigned char> buf = output::captureToBuffer();
        const int W = polyscope::view::bufferWidth;
        if (k == 0) {
            w = W / 2;
            h = polyscope::view::bufferHeight / 2;
            out.assign(size_t(cols * w) * rows * h * 3, 255);
        }
        // buffers are bottom row first, as saveImage expects, so the first tiles go at the end
        const int x0 = (k % cols) * w, y0 = (rows - 1 - k / cols) * h;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                for (int c = 0; c < 3; c++) {
                    const auto px = [&](int dx, int dy) { return int(buf[(size_t(2 * y + dy) * W + 2 * x + dx) * 4 + c]); };
                    out[(size_t(y0 + y) * cols * w + x0 + x) * 3 + c] = (unsigned char)((px(0, 0) + px(1, 0) + px(0, 1) + px(1, 1)) / 4);
                }
    }
    polyscope::saveImage(png.string(), out.data(), cols * w, rows * h, 3);
    show.endOffline();
}
} // namespace

// The slides before the shot one are drawn as in an export, so that it looks the same.
void slope::output::shot(Slideshow& show) {
    const int n = Options::ShotSlide;
    std::vector<double> times = Options::ShotTimes;
    std::sort(times.begin(), times.end());
    const path dir = path(Options::CachePath) / "shots";
    std::filesystem::create_directories(dir);
    const path png = dir / ("slide_" + std::to_string(n) + (times.empty() ? "" : "_times") + ".png");
    const bool exists = n < show.slideCount();

    if (!exists)
        spdlog::error("--shot {}: the deck has {} slides, numbered from 0", n, show.slideCount());
    else if (times.empty())
        show.stills(n + 1, [&](int i) { capture(i == n ? png : path()); });
    else
        sheet(show, n, times, png);

    // written even without an image, to say why
    std::string json = "{\n  \"slide\": " + std::to_string(n) + ",\n  \"slide_count\": " + std::to_string(show.slideCount());
    if (exists) {
        json += ",\n  \"title\": " + jsonString(show.slideTitle(n)) + ",\n  \"image\": " + jsonString(png.generic_string());
        if (!times.empty()) {
            json += ",\n  \"times\": [";
            for (size_t k = 0; k < times.size(); k++)
                json += (k ? ", " : "") + std::to_string(times[k]);
            json += "]";
        }
        // seconds after the slide change, as in times
        json += ",\n  \"settled_after\": " + std::to_string(show.changeDuration(n));
    }
    json += slidesAndErrorsJson(show) + "}\n";
    std::ofstream(dir / "status.json") << json;
    spdlog::info("--shot wrote {}", exists ? png.string() : (dir / "status.json").string());
    if (!exists)
        std::exit(1);
}
