#pragma once

#include "content/polyscope_primitives/Viewport.h"
#include "slides/ui/WindowManager.h"

namespace slope {

// Pop-up that saves the current camera view to a file in the views folder.
class CameraExporter {
    char filename_buf[256] = {};
    // Viewport whose camera is saved, or null for the full scene.
    ViewportPtr viewport;
    // View that the camera comes from, or null.
    CameraViewPtr view;
    bool focused = false;

    // Name typed in the pop-up, without spaces around it nor the extension.
    std::string typedName() const;
    // Writes the camera to a file, and returns the message to show.
    std::string save(const std::string& name) const;

public:
    // Prepares the pop-up for a viewport, or for the full scene when it is null. The name of the current view is already written.
    void open(const ViewportPtr& viewport, const CameraViewPtr& view);
    // Draws the pop-up. Returns a message once the camera is saved, and an empty text otherwise.
    std::string drawPopup(WindowManager& wm);
};

} // namespace slope
