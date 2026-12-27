#include "slides/deck/items/DeckItem.h"

namespace slope {

// these items drive the slide (or need the loader's registries) rather than
// build a primitive from the deck alone, so DeckLoader::addItem keeps
// their branch. Only their field list lives here, next to every other one, so
// it cannot drift from what the branch reads
std::vector<ItemSpec> customItemSpecs() {
    auto custom = [](const char* type, std::set<std::string> fields) {
        ItemSpec spec;
        spec.type = type;
        spec.kind = ItemSpec::Kind::Custom;
        spec.fields = std::move(fields);
        return spec;
    };

    // in the order DeckLoader::addItem tests them
    return {
        custom("keyframe", {}),
        custom("remove", {}),
        custom("set", {"at", "transform", "offset", "on", "two_sided", "alpha", "rot", "zoom", "depth",
                       "below", "above", "right_of", "left_of", "padding",
                       "reveal", "focus", "color", "fill_color", "thickness", "filled", "no_shadow",
                       "in", "background", "resolution"}),
        custom("replace", {"with"}),
        custom("object", {"id", "at", "transform", "follow", "offset", "alpha", "rot", "zoom", "view",
                          "on", "two_sided", "below", "above", "right_of", "left_of", "padding",
                          "group", "uniforms", "textures", "no_shadow", "in"}),
        custom("arrow", {"id", "alpha", "depth", "group"}),
        custom("box", {"id", "alpha", "padding", "padx", "pady",
                       "pad_left", "pad_right", "pad_top", "pad_bot", "thickness", "color",
                       "fill_color", "filled", "group"}),
        custom("stack", {"id", "at", "spacing", "align", "group"}),
        custom("viewport", {"at", "below", "above", "right_of", "left_of", "padding", "offset", "zoom",
                            "resolution", "background", "color", "thickness", "depth", "group",
                            "alpha", "rot", "on", "follow"}), // the last four give an error
        custom("camera", {"fly", "in", "follow"}),
        custom("sun", {"from", "darkness", "softness", "floor", "floor_up", "fly", "only_here"}),
        custom("pause", {}),
    };
}

// the "arrow" item carries its own fields inside its value, one level down
const std::set<std::string>& arrowFields() {
    static const std::set<std::string> f =
        {"id", "from", "to", "from_offset", "to_offset", "bend", "thickness", "color", "head", "margin"};
    return f;
}

} // namespace slope
