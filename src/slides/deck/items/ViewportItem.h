#ifndef VIEWPORTITEM_H
#define VIEWPORTITEM_H

#include "content/polyscope_primitives/Viewport.h"
#include "extern/json.hpp"

namespace slope {

class SlideManager;

// Reads "in:" and "- viewport:" of a deck, and remembers the viewports it names.
class ViewportItems {
public:
    // Forgets the names of the previous build.
    void clear() { named.clear(); }
    // Viewports of an "in:", which is a name or a list of names.
    std::vector<ViewportPtr> readIn(const nlohmann::json& item);
    // The viewport of this name in the deck, or null.
    ViewportPtr find(const std::string& name) const;

    // Viewport of a "- viewport:" item, after a check of its keys.
    ViewportPtr read(const nlohmann::json& item);
    // Label used without a place, empty for the full scene.
    static std::string defaultLabel(const ViewportPtr& v) { return v->isMain() ? "" : v->getName(); }
    // Applies "resolution", "background", "color", "thickness" and "depth" once the viewport is on the slide.
    // `before` is its state before a "set:", whose other settings stay.
    static void applyOptions(SlideManager& show, const ViewportPtr& v, const nlohmann::json& item, const StateInSlide* before = nullptr);
    // Refuses the keys that a viewport cannot have.
    static void check(const std::string& name, const nlohmann::json& item);

private:
    std::map<std::string, ViewportPtr> named;
    ViewportPtr add(const std::string& name);
};

} // namespace slope

#endif // VIEWPORTITEM_H
