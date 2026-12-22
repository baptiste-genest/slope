#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "content/config/ExternalTools.h"
#include "content/config/io.h"

void slope::output::pdf(Slideshow& show) {
    // /tmp is POSIX only, this is %TEMP% on Windows and /tmp elsewhere
    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path();
    auto slidePng = [&](int i) {
        return tmp_dir / ("slope_export_slide_" + std::to_string(i) + ".png");
    };
    show.stills(show.slideCount(), [&](int i) { capture(slidePng(i)); });

    const std::string out = Options::ProjectPath + Options::ProjectName + ".pdf";
    std::string cmd = quote(toolPath(Tool::Magick));
    for (int i = 0; i < show.slideCount(); i++)
        cmd += " " + quote(slidePng(i).string());
    cmd += " " + quote(out);
    spdlog::info("generating PDF: {}", out);
    if (runCommand(cmd) != 0)
        spdlog::error("PDF generation failed, ImageMagick `convert` returned non-zero");
    else
        spdlog::info("PDF saved to {}", out);
}
