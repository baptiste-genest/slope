#ifndef SHADOWS_H
#define SHADOWS_H

#include "libslope.h"

namespace slope {

// Draws the shadows of the 3D scene. Use Sun to set them on a slide.
struct Shadows {
    // Settings of the light and the shadows for one frame.
    struct Values {
        vec from = vec(0, 0, 1), up = vec(0, 0, 1);
        // 0 for sharp edges, 1 for the default blur, which depends on the size of the scene.
        scalar darkness = 0, softness = 1;
        scalar floor = 0, floor_darkness = 0;
        // Weight of the automatic floor, under the lowest object. It is mixed with the height above.
        scalar auto_floor = 0;
    };

    // Prepares the materials of polyscope. Call it before any structure is created.
    static void Init();
    // Sets the shadows of the next render. The size of the scene is computed once per `visit` of a slide,
    // so animations do not change the blur or the floor. `transition` goes from 0 to 1 during the slide change.
    static void Apply(const Values& v, int visit, parameter transition);
    // Sets the opacity of the shadow of a structure, 1 by default and 0 for no shadow.
    static void Cast(polyscope::Structure* s, scalar opacity);
};

} // namespace slope

#endif // SHADOWS_H
