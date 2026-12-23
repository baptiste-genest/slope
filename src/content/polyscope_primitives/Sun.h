#ifndef SUN_H
#define SUN_H

#include "content/authoring/Snippet.h"
#include "content/polyscope_primitives/Shadows.h"
#include <optional>

namespace slope {

// Light that casts the shadows of the 3D scene. Add it to a slide like a camera.
// The next slides keep it.
//   show << Sun::Add("morning");                    // edit everything in the Tuner
//   show << Sun{.from = vec(-1, 0, 1), .fly = 2};   // fixed direction, moves in 2 seconds
//   show << Sun{.off = true, .only_here = true};    // no shadow on this slide
// The params "sun/darkness", "sun/softness" and "sun/floor" are shared by all the suns.
// Each named sun also has its own, which use the shared values until you edit them.
struct Sun {
    // Invisible floor that receives the shadows.
    struct Floor {
        // Name of a param equal to "none", "auto" or "height". If unset, `height` is used, and no floor without it.
        std::string param;
        // Places the floor under the lowest object, computed once when the slide starts.
        bool automatic = false;
        std::optional<LiveScalar> height;
    };

    // Direction towards the sun, or name of a param or snippet that gives it.
    LiveVec from = vec(1, -1, 2);
    // 0 for no shadow, 1 for black. If unset, this field and the next ones use the shared settings.
    std::optional<LiveScalar> darkness;
    // Blur of the edges, 0 for sharp edges and 1 for the default blur.
    std::optional<LiveScalar> softness;
    std::optional<Floor> floor;
    // Normal of the floor. By default, the up axis of the camera.
    std::optional<LiveVec> floor_up;
    // Seconds to move from the previous sun. With 0, the shadows fade out and in instead.
    scalar fly = 0;
    // No light and no shadow.
    bool off = false;
    // Use this sun on this slide only.
    bool only_here = false;

    // Sun that you can edit in the Tuner under this name. `from` is its initial direction.
    static Sun Add(const std::string& name, const vec& from = vec(1, -1, 2));
    // Same as Add, when a param or a snippet with this name already gives the direction.
    static Sun Named(const std::string& name);

    // Sets the initial shared settings. Values saved in the Tuner have priority.
    static void ConfigureStyle(const Sun& style);
    // Sun used by the slides until another one is added. None by default.
    static void Configure(const std::optional<Sun>& sun);
    static const std::optional<Sun>& Default();

    // Current settings of its shadows.
    Shadows::Values cast() const;
    // Interpolates between two suns, `seconds` after the slide change. `transition` goes from 0 to 1 during it.
    static Shadows::Values Blend(const Shadows::Values& a, const Shadows::Values& b, scalar fly,
                                 scalar seconds, parameter transition);
};

} // namespace slope

#endif // SUN_H
