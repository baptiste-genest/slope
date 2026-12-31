#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include "slides/output/VideoEncoder.h"
#include "polyscope/polyscope.h"
#include <cstdlib>

// Each slide change is replayed as in transitions(), then the settled slide is held for
// RecordDwell seconds with the clocks still advancing.
void slope::output::video(Slideshow& show) {
    const int fps = std::max(1, Options::RecordFPS);
    const TimeTypeSec step = 1.0 / fps;
    const int dwell_frames = std::max(0, (int)(Options::RecordDwell * fps + 0.5));

    const std::string out = Options::ProjectPath + Options::ProjectName + ".mp4";
    VideoEncoder encoder(out, fps);
    size_t frame = 0;
    auto shot = [&]() {
        const auto pixels = captureToBuffer();
        if (encoder.add(pixels, polyscope::view::bufferWidth, polyscope::view::bufferHeight)) {
            frame++;
            return;
        }
        spdlog::error("the recording stopped at frame {}, {} was not written", frame, out);
        encoder.finish(); // removes the unfinished video
        std::exit(1);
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

    if (!encoder.finish()) {
        spdlog::error("video encoding failed, {} was not written", out);
        std::exit(1);
    }
    spdlog::info("{} frames saved to {}", frame, out);
}
