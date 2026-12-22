#include "slides/output/Outputs.h"
#include "polyscope/polyscope.h"
#include "polyscope/screenshot.h"

namespace {
polyscope::ScreenshotOptions options() {
    polyscope::ScreenshotOptions opts;
    opts.includeUI = true;
    opts.transparentBackground = false;
    return opts;
}
} // namespace

void slope::output::capture(const std::filesystem::path& png) {
    if (png.empty())
        polyscope::screenshotToBuffer(options());
    else
        polyscope::screenshot(png.string(), options());
}

std::vector<unsigned char> slope::output::captureToBuffer() {
    return polyscope::screenshotToBuffer(options());
}

std::string slope::output::quote(const std::string& s) {
    return "\"" + s + "\"";
}
