#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "content/config/io.h"
#include "content/screen_primitives/text/LateX.h"

void slope::output::web(Slideshow& show) {
    auto refuseOutsideFiles = [] {
        if (Options::OutsideProject.empty())
            return;
        spdlog::error("[web] only the project folder {} goes in the page, move these files into it:", Options::ProjectPath);
        for (const auto& f : Options::OutsideProject)
            spdlog::error("[web]   {}", f);
        std::exit(1);
    };
    refuseOutsideFiles();
    const path work = path(Options::BuildPath) / "web_export" / Options::WebExport;
    std::filesystem::remove_all(work);
    std::filesystem::create_directories(work);
    // every slide is drawn, because a plot makes the text of its legend only at that time
    show.stills(show.slideCount(), [&](int i) { capture(i ? path() : work / "poster.png"); });
    refuseOutsideFiles(); // those opened while drawing
    Latex::CopyImagesTo(work / "latex");

    // generic, because on Windows a path ending with "\\" would escape the next quote
    const std::pair<const char*, std::string> args[] = {
        {"WORK", work.generic_string()}, {"TARGET", Options::WebExport}, {"TITLE", Options::ProjectName},
        {"PROJECT", std::filesystem::absolute(Options::ProjectPath).generic_string()}, {"BUILD", Options::BuildPath},
        {"OUT", std::filesystem::current_path().generic_string()}};
    std::string cmd = quote(Options::PathToCMAKE);
    for (const auto& [name, value] : args)
        cmd += " " + quote(std::string("-D") + name + "=" + value);
    if (runCommand(cmd + " -P " + quote(Options::WebScripts + "/export.cmake")) != 0)
        std::exit(1);
    if (!Options::WebProblems.empty())
        spdlog::warn("[web] the page is written, but this will not show in it:");
    for (const auto& p : Options::WebProblems)
        spdlog::warn("[web]   {}", p);
}
