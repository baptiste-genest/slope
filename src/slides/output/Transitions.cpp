#include "slides/output/Outputs.h"
#include "slides/core/Slideshow.h"
#include <cstdio>

// Replays each slide change by back dating the clock renderSlide measures a transition by.
// Camera flights do not replay.
void slope::output::transitions(Slideshow& show) {
    const int samples = Options::ExportTransitionSamples;
    // keyed by project, so exporting two decks does not overwrite one another
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("slope_transitions_" + Options::ProjectName);
    std::filesystem::create_directories(dir);

    // zero padded on both axes, so a lexical sort is the order they play in
    auto shot = [&](int i, int k) {
        char name[64];
        std::snprintf(name, sizeof(name), "slide_%03d_step_%02d.png", i, k);
        capture(dir / name);
    };

    const int count = show.slideCount();
    for (int i = 0; i < count; i++) {
        spdlog::info("exporting transition into slide {} / {}", i + 1, count);
        show.beginChange(i);
        const TimeTypeSec step = show.changeDuration(i) / samples;
        for (int k = 0; k < samples; k++) {
            show.at(k * step, step);
            shot(i, k);
        }
        show.settleChange();
        show.at(Slideshow::Settled, step);
        shot(i, samples);
    }
    show.endOffline();
    spdlog::info("{} stills written to {}", count * (samples + 1), dir.string());
}
