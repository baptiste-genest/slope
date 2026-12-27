#ifndef SLIDE_H
#define SLIDE_H

#include "content/core/primitive.h"
#include "content/screen_primitives/ScreenPrimitive.h"
#include "content/polyscope_primitives/CameraView.h"
#include "content/polyscope_primitives/Sun.h"
#include "content/polyscope_primitives/Viewport.h"
#include "content/authoring/color_tools.h"
#include <optional>
#include <set>

namespace slope {

// Background color of a slide. It is streamed into a slide like a camera and is not a primitive.
struct Background {
    Color color;
    Background(const Color& c) : color(c) {}
    Background(const std::string& name) : color(Color(name)) {}
    Background(const char* name) : color(Color(std::string(name))) {}
    Background(float r, float g, float b, float a = 1) : color(Color(r, g, b, a)) {}
};

// One slide, made of primitives with their state. It also holds the title, the camera and the background.
struct Slide : public std::map<PrimitivePtr, StateInSlide> {

    // Adds a primitive with a state, or at a screen position.
    // A primitive that is already present gets the new state.
    void add(PrimitivePtr p, const StateInSlide& sis = {});
    void add(PrimitivePtr p, const vec2& pos);

    // Same as add(), but forced_order replaces the insertion rank given to a new primitive.
    void add(PrimitivePtr p, const StateInSlide& sis, int forced_order);

    // Primitives in drawing order, by depth and then by insertion, so the first added is behind.
    std::vector<PrimitiveInSlide> getDepthSorted() const;

    // Rank at which a primitive was added to this slide, or -1 if it is absent.
    int orderOf(const PrimitivePtr& p) const;

    // Adds a primitive together with its state.
    void add(PrimitiveInSlide pis);

    // Removes a primitive.
    void remove(PrimitivePtr ptr);

    // Title of the slide, set by a primitive that is marked exclusive.
    TextualPrimitivePtr title_primitive = nullptr;
    CameraViewPtr camera = nullptr;
    // Cameras of the other viewports. Those without one get it from SlideViewports::complete.
    std::map<ViewportPtr, CameraViewPtr> cameras;
    // False for a step, which is a copy of the slide before.
    bool starts_frame = true;
    // Viewports placed by hand, which stay on the slide without objects.
    std::set<ViewportPtr> named_viewports;
    // When unset, the "background" parameter of the deck is used, see Slideshow.
    std::optional<Color> background;
    // Sun of this slide, if any. The next frame starts with kept_sun.
    std::optional<Sun> sun, kept_sun;
    // Current settings of the shadows.
    Shadows::Values shadows() const { return sun ? sun->cast() : Shadows::Values(); }

    // The screen primitives of the slide with their state.
    std::map<ScreenPrimitivePtr, StateInSlide> getScreenPrimitives() const;

    // The polyscope primitives of the slide with their state.
    std::map<PolyscopePrimitivePtr, StateInSlide> getPolyscopePrimitives() const;

    // Text of the title, or an empty string.
    std::string getTitle() const;

    // Moves the cameras to the views of the slide, smoothly when fly is true. The full scene stays when the slide has no camera.
    // With keep_turned, the viewports whose camera was turned by hand keep it.
    void setCam(bool fly = true, bool keep_turned = false) const;
    // Same, when coming from the previous slide. The cameras that both slides use do not move.
    void setCamAfter(const Slide& previous) const;

    // True when both slides use the same camera view, or both have none.
    bool sameCamera(const Slide& other) const;

    // Time in seconds that the show waits on this slide before moving on. 0 means no automatic move.
    TimeTypeSec pause_duration = 0;

private:
    std::map<PrimitivePtr, int> insertion_order;
    int insertion_counter = 0;
};

} // namespace slope

#endif // SLIDE_H
