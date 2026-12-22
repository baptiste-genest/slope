#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "content/config/ReloadErrors.h"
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

std::string slope::output::jsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\')
            out += '\\', out += char(c);
        else if (c == '\n')
            out += "\\n";
        else if (c < 0x20)
            out += ' ';
        else
            out += char(c);
    }
    return out + "\"";
}

std::string slope::output::slidesAndErrorsJson(const Slideshow& show) {
    // number is the one shown in the corner of the slide, so the author uses it
    std::string json = ",\n  \"slides\": [";
    for (int i = 0; i < show.slideCount(); i++)
        json += std::string(i ? "," : "") + "\n    {\"number\": " + std::to_string(show.slideNumber(i)) + ", \"title\": " + jsonString(show.slideTitle(i)) + "}";
    json += "\n  ],\n  \"errors\": [";
    bool first = true;
    for (const auto& [file, msg] : ReloadErrors::all()) {
        json += std::string(first ? "" : ",") + "\n    {\"file\": " + jsonString(file.generic_string()) + ", \"message\": " + jsonString(msg) + "}";
        first = false;
    }
    return json + (first ? "]\n" : "\n  ]\n");
}
