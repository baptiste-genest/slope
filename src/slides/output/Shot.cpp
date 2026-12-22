#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "polyscope/polyscope.h"
#include "polyscope/screenshot.h"
#include <algorithm>
#include <cstdio>
#include <fstream>

namespace {
// Tiles of a sheet, reduced by an integer factor, at most cols a row.
struct Sheet {
    int count, cols, rows, factor, w = 0, h = 0;
    std::vector<unsigned char> out;

    explicit Sheet(int n)
        : count(n), cols(n <= 2 ? n : n == 4 ? 2 : n <= 9 ? 3 : 4), rows((n + cols - 1) / cols), factor(n <= 4 ? 2 : 4) {}

    // Puts the capture buf as tile k.
    void add(int k, const std::vector<unsigned char>& buf) {
        const int W = polyscope::view::bufferWidth;
        if (out.empty()) {
            w = W / factor;
            h = polyscope::view::bufferHeight / factor;
            out.assign(size_t(cols * w) * rows * h * 3, 255);
        }
        // buffers are bottom row first, as saveImage expects, so the first tiles go at the end
        const int x0 = (k % cols) * w, y0 = (rows - 1 - k / cols) * h;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                for (int c = 0; c < 3; c++) {
                    int sum = 0;
                    for (int dy = 0; dy < factor; dy++)
                        for (int dx = 0; dx < factor; dx++)
                            sum += buf[(size_t(factor * y + dy) * W + factor * x + dx) * 4 + c];
                    // a grey line on the right and bottom edges separates the tiles
                    const bool edge = x == w - 1 || y == 0;
                    out[(size_t(y0 + y) * cols * w + x0 + x) * 3 + c] = edge ? 160 : (unsigned char)(sum / (factor * factor));
                }
    }

    void save(const slope::path& png) { polyscope::saveImage(png.string(), out.data(), cols * w, rows * h, 3); }
};

// Draws slide n at each time, side by side, into png.
void instants(slope::Slideshow& show, int n, const std::vector<double>& times, const slope::path& png) {
    using namespace slope;
    if (n > 0)
        show.stills(n, [](int) { output::capture(path()); });
    show.beginChange(n);
    Sheet sheet((int)times.size());
    for (int k = 0; k < (int)times.size(); k++) {
        const double dt = std::max(0., times[k]);
        // the clocks of the slide run from the change, as when it is presented
        show.at(dt, 1. / 30, true);
        char label[32];
        std::snprintf(label, sizeof(label), "t = %.2f s", dt);
        show.setLabel(label);
        sheet.add(k, output::captureToBuffer());
    }
    sheet.save(png);
    show.endOffline();
}
} // namespace

// The slides before a shot one are drawn as in an export, so that it looks the same.
void slope::output::shot(Slideshow& show) {
    std::vector<int> slides = Options::ShotSlides;
    if (slides.empty())
        for (int i = 0; i < show.slideCount(); i++)
            slides.push_back(i);
    std::sort(slides.begin(), slides.end());
    slides.erase(std::unique(slides.begin(), slides.end()), slides.end());
    std::vector<double> times = Options::ShotTimes;
    std::sort(times.begin(), times.end());

    const path dir = Options::ShotDir.empty() ? path(Options::CachePath) / "shots" : std::filesystem::absolute(Options::ShotDir);
    std::filesystem::create_directories(dir);
    const auto image = [&](int n) { return dir / ("slide_" + std::to_string(n) + (times.empty() ? "" : "_times") + ".png"); };
    const bool exists = !slides.empty() && slides.back() < show.slideCount();
    // one slide asked by its number keeps the short status
    const bool one = Options::ShotSlides.size() == 1;

    if (!exists) {
        spdlog::error("--shot: the deck has {} slides, numbered from 0", show.slideCount());
    } else if (!times.empty()) {
        instants(show, slides[0], times, image(slides[0]));
    } else if (one) {
        show.stills(slides[0] + 1, [&](int i) { capture(i == slides[0] ? image(i) : path()); });
    } else {
        Sheet sheet((int)slides.size());
        int k = 0;
        show.stills(slides.back() + 1, [&](int i) {
            if (!std::binary_search(slides.begin(), slides.end(), i))
                return capture(path());
            capture(image(i));
            sheet.add(k++, captureToBuffer());
        });
        sheet.save(dir / "sheet.png");
    }

    // written even without an image, to say why
    std::string json = "{\n  \"slide_count\": " + std::to_string(show.slideCount());
    if (exists && one) {
        const int n = slides[0];
        json += ",\n  \"slide\": " + std::to_string(n) + ",\n  \"title\": " + jsonString(show.slideTitle(n)) +
                ",\n  \"image\": " + jsonString(image(n).generic_string());
        if (!times.empty()) {
            json += ",\n  \"times\": [";
            for (size_t k = 0; k < times.size(); k++)
                json += (k ? ", " : "") + std::to_string(times[k]);
            json += "]";
        }
        // seconds after the slide change, as in times
        json += ",\n  \"settled_after\": " + std::to_string(show.changeDuration(n));
    } else if (exists) {
        json += ",\n  \"sheet\": " + jsonString((dir / "sheet.png").generic_string()) + ",\n  \"shots\": [";
        for (size_t k = 0; k < slides.size(); k++)
            json += std::string(k ? "," : "") + "\n    {\"slide\": " + std::to_string(slides[k]) +
                    ", \"title\": " + jsonString(show.slideTitle(slides[k])) +
                    ", \"image\": " + jsonString(image(slides[k]).generic_string()) + "}";
        json += "\n  ]";
    }
    json += slidesAndErrorsJson(show) + "}\n";
    std::ofstream(dir / "status.json") << json;
    spdlog::info("--shot wrote {}", (dir / (exists ? (one ? image(slides[0]).filename() : path("sheet.png")) : path("status.json"))).string());
    if (!exists)
        std::exit(1);
}
