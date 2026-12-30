#ifndef VIEWPORT_H
#define VIEWPORT_H

#include "content/authoring/color_tools.h"
#include "content/polyscope_primitives/CameraView.h"
#include "content/screen_primitives/ScreenPrimitive.h"

namespace slope {

// How a viewport is drawn on a slide.
struct ViewportLook {
    // The one of the slide when unset.
    std::optional<Color> background;
    // Line around the viewport. No line when unset.
    std::optional<Color> line;
    // Width of the line, in pixels of a slide 1080 high.
    scalar thickness = 3;
};

// A rectangle of the slide with its own 3D view. Objects are placed in it with In(...), and it is drawn with its own camera.
// The full scene is the viewport Main(), which can also be moved to a rectangle.
class Viewport : public ScreenPrimitive {
public:
    // The viewport of this name, created the first time.
    static ViewportPtr Add(const std::string& name);
    // The full scene.
    static ViewportPtr Main();
    // The viewport of this name, or null when nothing created it.
    static ViewportPtr Find(const std::string& name);

    Viewport(const std::string& name);

    const std::string& getName() const { return name; }
    bool isMain() const { return name == "main"; }

    // Default place, the label with the name of the viewport, or the whole slide for Main().
    ScreenPrimitiveInSlide place();
    using ScreenPrimitive::at;
    // Places it at a relative position, with a relative width and height.
    ScreenPrimitiveInSlide at(const vec2& center, const vec2& size);
    // Same viewport with a look, as in show << left->with(left->place(), {.line = Color("black")}).
    static ScreenPrimitiveInSlide with(ScreenPrimitiveInSlide placed, const ViewportLook& look);

    // Order between viewports. All of them are under the 2D items.
    void setOrder(int order) { setDepth(under_items + order); }

    // Progress of a move between two slides. A viewport that gets smaller leaves before the new ones appear at the middle,
    // and one that gets larger waits until the old ones are gone.
    static scalar glide(scalar t, const StateInSlide& from, const StateInSlide& to);

    // Moves the camera of the viewport. With keep_turned, a camera that was turned by hand and is still the same view stays.
    void setCamera(const CameraViewPtr& view, bool fly, bool keep_turned = false);
    // Takes the camera of another viewport on screen that uses this view, and returns false when there is none.
    bool joinCamera(const CameraViewPtr& view);
    // View that the camera comes from.
    const CameraViewPtr& getCamera() const { return state().view; }
    // Names of the viewports on screen that use the view of this file, or an empty text. One is left out, the full scene when it is null.
    static std::string Using(const std::string& file, const ViewportPtr& except);

    // While it exists, polyscope::view is the camera of this viewport.
    class Scope {
        int previous;
        CameraView::State* previous_state;

    public:
        explicit Scope(Viewport& v);
        ~Scope();
    };

    // True once a viewport was created. Nothing changes for the other shows.
    static bool used() { return !all().empty(); }
    // Starts and ends a frame. Arrange gives the rectangles, the objects and the shared cameras to polyscope.
    static void NewFrame();
    static void Arrange();
    // Says which viewports show a structure during this frame. Only the changes since `sent` go to polyscope.
    static void Show(polyscope::Structure* s, const std::vector<ViewportPtr>& in, SentVisibility& sent);
    // The viewport on top at a position of the window, or null for the full scene.
    static ViewportPtr Under(const ImVec2& pixel);
    // The viewport that shows a structure. It is the full scene if the structure is in it, and null if several others show it.
    static ViewportPtr Showing(polyscope::Structure* s);
    // Position on the slide of a point of the scene seen by this viewport, or nothing when it is not on the slide.
    std::optional<vec2> toSlide(const vec& p);
    // The active viewport of polyscope, or null when the show has no viewports.
    static Viewport* Drawn();
    bool onScreen() const { return slot >= 0; }
    // Same as in CameraView, for the camera of every viewport.
    static void replayFlights(float seconds);
    static void endReplays();
    // Centers each camera on the point it follows.
    static void followPoints();

    // ScreenPrimitive interface
public:
    vec2 getSize() const override;
    void syncToState(const StateInSlide& sis) override;

protected:
    void draw(const TimeObject& t, const StateInSlide& sis) override { show(sis); }
    void playIntro(const TimeObject& t, const StateInSlide& sis) override { show(sis); }
    void playOutro(const TimeObject& t, const StateInSlide& sis) override { show(sis); }

private:
    // Viewports are drawn before the items that are placed next to them.
    static constexpr int under_items = -1000;

    std::string name;
    ViewportLook look;

    // Rectangle of this frame, relative to the slide.
    vec2 center = vec2(0.5, 0.5), size = vec2(1, 1);
    // Size of the state, before the scale.
    vec2 extent;
    bool shown = false;

public:
    // Size before the scale, relative to the slide.
    const vec2& getExtent() const { return extent; }

private:
    // Index in polyscope, or -1. Only viewports on screen have one, because polyscope has at most 64.
    int slot = -1;
    // Got its slot during this frame, so it may not be drawn yet.
    bool fresh = false;

    // The camera waits for the objects to be drawn, because a snippet has no geometry before.
    bool must_frame = false;
    // True when the camera can fly to the objects.
    bool may_fly = false;
    // Not used by the full scene, see state().
    CameraView::State camera_state;
    CameraView::State& state() { return isMain() ? CameraView::main_state : camera_state; }
    const CameraView::State& state() const { return isMain() ? CameraView::main_state : camera_state; }
    // Last view given to the viewports that share this camera.
    glm::mat4 shared_view = glm::mat4(1);

    static std::vector<ViewportPtr>& all();
    struct Shown {
        polyscope::Structure* structure;
        std::vector<ViewportPtr> in;
        SentVisibility* sent;
    };
    static std::vector<Shown>& objects();

    void show(const StateInSlide& sis);
    void takeSlot();
    void releaseSlot();
    static void sortSlots(std::vector<Viewport*> on);
    static void placeMain();
    static void showObjects();
    static void shareCameras();
};

// Places an object in viewports, as in show << In(left, mesh->at("spot")).
PrimitiveInSlide In(const std::vector<ViewportPtr>& viewports, PrimitiveInSlide object);
inline PrimitiveInSlide In(const ViewportPtr& viewport, const PrimitiveInSlide& object) { return In(std::vector<ViewportPtr>{viewport}, object); }
inline PrimitiveInSlide In(const std::vector<ViewportPtr>& viewports, const PrimitivePtr& object) { return In(viewports, {object, StateInSlide()}); }
inline PrimitiveInSlide In(const ViewportPtr& viewport, const PrimitivePtr& object) { return In(viewport, {object, StateInSlide()}); }

// Camera of some viewports. Viewports with the same view share it, so turning one turns the others.
struct CameraInViewports {
    std::vector<ViewportPtr> viewports;
    CameraViewPtr camera;
};
inline CameraInViewports In(const std::vector<ViewportPtr>& viewports, const CameraViewPtr& camera) { return {viewports, camera}; }
inline CameraInViewports In(const ViewportPtr& viewport, const CameraViewPtr& camera) { return {{viewport}, camera}; }

} // namespace slope

#endif // VIEWPORT_H
