#include "content/polyscope_primitives/Sun.h"
#include "content/authoring/Params.h"
#include "content/polyscope_primitives/CameraView.h"
#include "math/easing.h"
#include <algorithm>
#include <cmath>

namespace slope {

static std::optional<Sun> show_sun;
// Shared floor_up, if any.
static std::optional<LiveVec> show_floor_up;

void Sun::ConfigureStyle(const Sun& s) {
    auto number = [](const std::optional<LiveScalar>& v, scalar def) { return v ? v->value() : def; };
    const bool height = s.floor && s.floor->height;
    show_floor_up = s.floor_up;
    Params::Add("sun/darkness", number(s.darkness, 0.5), 0, 1);
    Params::AddAtLeast("sun/softness", number(s.softness, 1));
    Params::AddEnum("sun/floor", {"none", "auto", "height"},
                    height ? "height" : s.floor && s.floor->automatic ? "auto" : "none");
    Params::Add("sun/floor_height", height ? s.floor->height->value() : 0);
}

void Sun::Configure(const std::optional<Sun>& sun) { show_sun = sun; }
const std::optional<Sun>& Sun::Default() { return show_sun; }

Sun Sun::Add(const std::string& name, const vec& from) {
    Params::AddDir(name, from);
    return Named(name);
}

Sun Sun::Named(const std::string& name) {
    if (!Params::components("sun/darkness"))
        ConfigureStyle(Sun());
    // a sun named "sun" uses the shared settings directly
    if (name != "sun")
        for (const char* key : {"/darkness", "/softness", "/floor", "/floor_height"})
            Params::Follow(name + key, std::string("sun") + key);
    return Sun{.from = name, .darkness = name + "/darkness", .softness = name + "/softness", .floor = Floor{.param = name + "/floor"}};
}

Shadows::Values Sun::cast() const {
    if (!Params::components("sun/darkness"))
        ConfigureStyle(Sun());
    // disable the shadows when the snippet fails, otherwise the scene would be dark
    auto usable = [](const vec& d) { return d.allFinite() && d.norm() > 1e-9; };
    auto number = [](const LiveScalar& s, scalar def) {
        const scalar x = s.value();
        return std::isfinite(x) ? x : def;
    };
    // always read the shared settings, so that the Tuner lists them
    const scalar dark = number("sun/darkness", 0), soft = number("sun/softness", 1);
    Params::choice("sun/floor");

    Shadows::Values v;
    const vec direction = from.value();
    if (off || !usable(direction))
        return v;
    v.from = direction.normalized();
    v.darkness = std::clamp<scalar>(darkness ? number(*darkness, 0) : dark, 0, 1);
    v.softness = std::max<scalar>(softness ? number(*softness, 1) : soft, 0);
    const std::optional<LiveVec>& normal = floor_up ? floor_up : show_floor_up;
    const vec axis = normal ? normal->value() : CameraView::sceneUp();
    v.up = usable(axis) ? vec(axis.normalized()) : CameraView::sceneUp();

    Floor f = floor.value_or(Floor{.param = "sun/floor"});
    if (!f.param.empty()) {
        const std::string kind = Params::choice(f.param);
        f.automatic = kind == "auto";
        if (kind == "height")
            f.height = f.param + "_height";
    }
    if (!f.automatic && !f.height)
        return v;
    v.floor_darkness = v.darkness;
    if (f.automatic)
        v.auto_floor = 1;
    else
        v.floor = number(*f.height, 0);
    return v;
}

// Spherical interpolation between two unit vectors.
static vec alongArc(const vec& a, const vec& b, scalar t) {
    const scalar angle = std::acos(std::clamp<scalar>(a.dot(b), -1, 1));
    vec side = b - a.dot(b) * a;
    if (side.norm() < 1e-6) {
        if (angle < 1)
            return b;
        side = a.cross(std::abs(a.x()) < 0.9 ? vec(1, 0, 0) : vec(0, 1, 0)); // opposite vectors, any arc works
    }
    return std::cos(t * angle) * a + std::sin(t * angle) * side.normalized();
}

Shadows::Values Sun::Blend(const Shadows::Values& a, const Shadows::Values& b, scalar fly,
                           scalar seconds, parameter transition) {
    const scalar t = std::clamp<scalar>(transition, 0, 1);
    auto mix = [t](scalar x, scalar y) { return x + t * (y - x); };
    // if one side has no shadow, use the direction of the other, so that the shadows fade without moving
    Shadows::Values v = b.darkness > 0 ? b : a;
    v.darkness = mix(a.darkness, b.darkness);
    v.floor_darkness = mix(a.floor_darkness, b.floor_darkness);
    if (a.darkness > 0 && b.darkness > 0) {
        v.softness = mix(a.softness, b.softness);
        if (fly > 0)
            v.from = alongArc(a.from, b.from, rate::smooth(std::clamp<scalar>(seconds / fly, 0, 1)));
        else if ((a.from - b.from).norm() > 1e-6) {
            v.from = t < 0.5 ? a.from : b.from;
            v.darkness *= std::abs(1 - 2 * t);
            v.floor_darkness *= std::abs(1 - 2 * t);
        }
    }
    const Shadows::Values& ground = b.floor_darkness > 0 ? b : a;
    v.up = ground.up;
    v.floor = ground.floor;
    v.auto_floor = ground.auto_floor;
    if (a.floor_darkness > 0 && b.floor_darkness > 0) {
        // an automatic floor has no height, so only its weight is mixed
        v.floor = mix(a.auto_floor == 1 ? b.floor : a.floor, b.auto_floor == 1 ? a.floor : b.floor);
        v.auto_floor = mix(a.auto_floor, b.auto_floor);
    }
    return v;
}

} // namespace slope
