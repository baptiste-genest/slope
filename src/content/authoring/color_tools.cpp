#include "content/authoring/color_tools.h"
#include "content/config/Options.h"
#include <spdlog/spdlog.h>

namespace slope {

Color::Color(std::string l, ColorType def) : label(l) {
    // The name is held and not declared, because a snippet section can own it instead.
    // a project written before colours moved into Params keeps its file, and
    // it is worth more than the default the caller passed
    std::ifstream f(slope::Options::ProjectViewsPath + label + ".color");
    if (f) {
        ColorType c;
        if (f >> c.x >> c.y >> c.z >> c.w)
            def = c;
    }
    value = def;
}

} // namespace slope

// inverse of polyscope's tonemapping, so its clear colour lands on the slide colour
std::array<float, 4> slope::inverseTonemap(std::array<float, 4> c) {
    const auto& E = *polyscope::render::engine;
    float rgb[3], lum = 0;
    const float w[3] = {0.2126f, 0.7152f, 0.0722f};
    for (int i = 0; i < 3; i++) {
        rgb[i] = std::pow(std::clamp(c[i], 0.f, 1.f), E.gamma);
        lum += w[i] * rgb[i];
    }
    if (lum <= 1e-6f)
        return {0, 0, 0, c[3]};
    // root of L²/wl² + (1-lum)L - lum = 0, the extended Reinhard solved for L
    const float a = 1.f / (E.whiteLevel * E.whiteLevel), b = 1.f - lum;
    const float L = (-b + std::sqrt(b * b + 4.f * a * lum)) / (2.f * a);
    for (int i = 0; i < 3; i++)
        c[i] = rgb[i] * (L / lum) / E.exposure;
    return c;
}
