#pragma once

#include "slides/core/Slide.h"
#include "slides/ui/DragEditor.h"

namespace slope {

// Shows the borders of the viewports of the slide. Dragging a side or a corner resizes the viewport.
class ViewportBorders {
    bool visible = false;

    // Side of a viewport on each axis, -1 for the left or top, 1 for the right or bottom, 0 for none.
    struct Grip {
        ViewportPtr viewport;
        int side[2] = {0, 0};
    };
    Grip held;
    // From the mouse to the side that it holds.
    vec2 offset = vec2::Zero();
    // Place of the label when the drag started, for undo.
    AnchorState before;
    bool moved = false;

    // The side or the corner under a position of the slide, on the viewport that is on top.
    static Grip find(const Slide& slide, const vec2& p);
    // Moves the held sides to a position. The other sides stay.
    void resize(const Slide& slide, const vec2& p) const;
    static void draw(const Slide& slide, const Grip& lit);

public:
    void toggle() { visible = !visible; }
    bool isVisible() const { return visible; }
    // Ends the drag, before an undo.
    void release() { held = {}; }
    // Draws the borders and handles the mouse. Call it once per frame. With active false, the mouse does nothing.
    void handle(const Slide& slide, DragEditor& editor, bool active);
    // True when a viewport of the slide can be resized, which needs a label.
    static bool any(const Slide& slide);
};

} // namespace slope
