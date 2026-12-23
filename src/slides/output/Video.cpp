#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "content/config/ExternalTools.h"
#include "content/config/io.h"
#include <cstdio>

// Each slide change is replayed as in transitions(), then the settled slide is held for
// RecordDwell seconds with the clocks still advancing. Frames are numbered globally so
// ffmpeg reads one sequence.
void slope::output::video(Slideshow& show) {
    const int fps = std::max(1, Options::RecordFPS);
    const TimeTypeSec step = 1.0 / fps;
    const int dwell_frames = std::max(0, (int)(Options::RecordDwell * fps + 0.5));

    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("slope_record_" + Options::ProjectName);
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    size_t frame = 0;
    auto shot = [&]() {
        char name[32];
        std::snprintf(name, sizeof(name), "frame_%06zu.png", frame++);
        capture(dir / name);
    };

    TimeTypeSec start = 0;
    const int count = show.slideCount();
    for (int i = 0; i < count; i++) {
        spdlog::info("recording slide {} / {}", i + 1, count);
        show.beginChange(i);
        show.film(start);
        const TimeTypeSec span = show.changeDuration(i);
        for (TimeTypeSec dt = 0; dt < span; dt += step) {
            show.at(dt, step);
            shot();
        }
        show.settleChange();
        for (int f = 0; f < dwell_frames; f++) {
            show.at(span + f * step, step);
            shot();
        }
        start += span + dwell_frames * step;
    }
    show.endOffline();

    const std::string out = Options::ProjectPath + Options::ProjectName + ".mp4";
    const std::string cmd = quote(toolPath(Tool::FFmpeg)) + " -y -loglevel error -framerate " + std::to_string(fps) + " -i " + quote((dir / "frame_%06d.png").string()) + " -c:v libx264 -pix_fmt yuv420p -movflags +faststart" + " -vf \"scale=trunc(iw/2)*2:trunc(ih/2)*2\" " + quote(out);
    spdlog::info("encoding {} frames to {}", frame, out);
    if (runCommand(cmd) != 0)
        spdlog::error("video encoding failed, ffmpeg returned non-zero");
    else
        spdlog::info("video saved to {}", out);
}
