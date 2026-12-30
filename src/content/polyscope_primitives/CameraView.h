#ifndef CAMERAVIEW_H
#define CAMERAVIEW_H

#include <optional>
#include "content/polyscope_primitives/PolyscopePrimitive.h"
#include "content/config/Options.h"
#include <fstream>
#include <functional>
#include "extern/json.hpp"

namespace slope {

// Path of a view file. A name that is not absolute is looked up in the views folder, with .json added.
std::string formatCameraFilename(std::string file);
// Removes the window size from the json of a saved camera, so it fits any window.
std::string removeResolutionFromCamfile(std::string json);

class CameraView;
using CameraViewPtr = std::shared_ptr<CameraView>;
// What one camera remembers of its last view.
struct CameraState {
    struct Flight {
        glm::mat4 start, target;
        float start_fov, target_fov, seconds;
    };
    // View that the camera comes from, or null.
    CameraViewPtr view;
    std::optional<vec> up;
    std::optional<Flight> replayed;
    // View at the end of the last move.
    glm::mat4 landing = glm::mat4(1);
    // 3D point at the center of the view, or null.
    std::function<std::optional<vec>()> point;
};

// A camera position that a slide can switch to.
class CameraView {
public:
    // Converts an Eigen vector to a glm vector.
    static glm::vec3 toVec3(const vec& x) {
        return glm::vec3(x(0), x(1), x(2));
    }
    // View looking from `from` to `to`, with `up` as the vertical. With fly, the camera moves smoothly to it.
    CameraView(const glm::vec3& from, const glm::vec3& to, const glm::vec3& up,
               bool fly = false) : from(from), to(to), up(up), flyTo(fly) {
        fromFile = false;
    }

    // View from the json saved by polyscope.
    CameraView(std::string json, bool fly) : jsonContent(json), flyTo(fly) {
        fromFile = true;
    }

    CameraView() {}
    // Builds a view from a position.
    static CameraViewPtr Add(const vec& from, const vec& to, const vec& up = vec(0, 1, 0),
                             bool flyTo = false);
    // Builds a view from a saved camera file, named as in formatCameraFilename.
    static CameraViewPtr Add(std::string json_file, bool flyTo = false);

public:
    // View that frames objects. `look` gives the position and the target each time the view is enabled.
    // The file views/<name>.json replaces it once it exists.
    using Framing = std::function<void(glm::vec3& from, glm::vec3& to)>;
    static CameraViewPtr Frame(const std::string& name, const Framing& look, bool flyTo = false);
    // Position from which a box fits in a view of this vertical fov, in degrees, and aspect ratio.
    // The direction is the one of the view at the start of a show.
    static void fit(const glm::vec3& lo, const glm::vec3& hi, float fov, float aspect, glm::vec3& from, glm::vec3& to);

    bool isFraming() const { return bool(framing); }
    void setFraming(const Framing& look) { framing = look; }

    // Keeps a moving point at the center of the view. The mouse can still turn and zoom.
    // `name` identifies the point. `point` returns nullopt while its position is unknown.
    void setFollow(const std::string& name, const std::function<std::optional<vec>()>& point);
    bool isFollowing() const { return bool(point); }
    // Centers the current camera on its point. `other` is a second view matrix to move in the same way.
    static void followPoint(glm::mat4* other = nullptr);
    // File of the view, or an empty string.
    const std::string& getFile() const { return file; }
    // Saves the current camera to a file, and uses it for this view if the file is its own.
    // Returns false when the file cannot be written.
    bool save(const std::string& path);
    // True when both give the same camera. The other one was enabled before.
    bool sameAs(const CameraView& other) const;

    // Moves the current camera to a view. With keep_turned, it does not move if isTurned() is true for this view.
    static void Show(const CameraViewPtr& view, bool fly, bool keep_turned = false);
    // True when the current camera comes from the same view and was then turned by hand.
    bool isTurned() const;

    // Moves the camera to the view. With allow_fly false, it jumps there at once, as needed
    // when going through the slide menu or skipping a frame.
    void enable(bool allow_fly = true) {
        const bool fly = flyTo && allow_fly;
        State& state = *current;
        state.replayed.reset();
        state.point = point;
        if (framing)
            frame();
        // polyscope's own flight lasts 0.4s, so jump, read the target, step back and fly there
        const glm::mat4 start = polyscope::view::getCameraViewMatrix();
        const float start_fov = polyscope::view::fov;
        if (fromFile) {
            polyscope::view::setCameraFromJson(jsonContent, false);
            if (saved_fov > 0)
                polyscope::view::fov = saved_fov;
        } else {
            if (framing) {
                polyscope::view::fov = saved_fov;
                polyscope::view::viewCenter = to; // dragging orbits around the objects
            }
            // a saved view may have left another axis, and dragging orbits around it
            polyscope::view::upDir = closestAxis(up);
            polyscope::view::lookAt(from, to, up, false);
        }
        state.landing = polyscope::view::getCameraViewMatrix();
        state.up = fromFile ? upAxisOf(polyscope::view::getCameraViewMatrix()) : toVec(closestAxis(up));
        if (!fly)
            return;
        const glm::mat4 target = polyscope::view::getCameraViewMatrix();
        const float target_fov = polyscope::view::fov;
        // polyscope flights use the real time, and an export does not
        if (Options::ExportMode) {
            state.replayed = CameraState::Flight{start, target, start_fov, target_fov, fly_seconds};
            return;
        }
        polyscope::view::setCameraViewMatrix(start);
        polyscope::view::fov = start_fov;
        polyscope::view::startFlightTo(target, target_fov, fly_seconds);
    }
    // Duration of the flight in seconds.
    void setFlightDuration(float seconds) { fly_seconds = seconds; }
    // Up axis of the last enabled view, or the one of polyscope if there is none.
    static vec sceneUp() { return current->up ? *current->up : toVec(polyscope::view::upDir); }
    // Places the camera `seconds` after the start of the last flight. Used by exports.
    static void replayFlight(float seconds);
    // Moves the camera to the end of the last flight and forgets the flight.
    static void endReplay();
    // Projection times view of the camera at the end of its flight.
    static glm::mat4 destination();
    // Up axis of a view matrix. The "upDir" of a saved view is not reliable because polyscope can change it.
    static vec upAxisOf(const glm::mat4& view);
    // Returns to the home view of polyscope.
    void disable() {
        polyscope::view::resetCameraToHomeView();
    }

private:
    // Axis of polyscope closest to a direction.
    static polyscope::view::UpDir closestAxis(const glm::vec3& d) {
        using Up = polyscope::view::UpDir;
        const glm::vec3 a = glm::abs(d);
        if (a.z >= a.x && a.z >= a.y) return d.z < 0 ? Up::NegZUp : Up::ZUp;
        if (a.y >= a.x) return d.y < 0 ? Up::NegYUp : Up::YUp;
        return d.x < 0 ? Up::NegXUp : Up::XUp;
    }

    static vec toVec(polyscope::view::UpDir d);
public:
    // What the camera of a viewport remembers, see Viewport::Scope. The full scene by default.
    using State = CameraState;
    static inline State main_state;
    static inline State* current = &main_state;

private:
    // Reads the file again.
    void read();
    // Sets the view for a framing.
    void frame();
    std::string file;
    Framing framing;
    std::string point_name;
    std::function<std::optional<vec>()> point;

    bool fromFile = false;
    glm::vec3 from, to, up;
    std::string jsonContent;
    bool flyTo;
    float fly_seconds = 0.4f;
    float saved_fov = -1;

public:
    // Sets the field of view applied when the view is enabled.
    void setSavedFov(float f) { saved_fov = f; }
};

} // namespace slope

#endif // CAMERAVIEW_H
