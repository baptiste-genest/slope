#include "slides/deck/items/ViewportItem.h"
#include "slides/core/SlideManager.h"
#include "slides/deck/items/JsonRead.h"

namespace slope {

using nlohmann::json;

ViewportPtr ViewportItems::add(const std::string& name) {
    return named[name] = Viewport::Add(name);
}

ViewportPtr ViewportItems::find(const std::string& name) const {
    const auto it = named.find(name);
    return it == named.end() ? nullptr : it->second;
}

std::vector<ViewportPtr> ViewportItems::readIn(const json& item) {
    const json& in = item["in"];
    std::vector<ViewportPtr> out;
    const json list = in.is_array() ? in : json::array({in});
    for (const auto& name : list) {
        if (!name.is_string() || name.get<std::string>().empty())
            throw std::runtime_error("\"in:\" takes the name of a viewport or a list of names, such as [main, left], not " + in.dump());
        out.push_back(add(name.get<std::string>()));
    }
    if (out.empty())
        throw std::runtime_error("\"in:\" is an empty list. Write the names of the viewports, or \"in: main\" for the full scene");
    return out;
}

ViewportPtr ViewportItems::read(const json& item) {
    if (!item["viewport"].is_string())
        throw std::runtime_error("\"viewport:\" takes a name, such as \"- viewport: left\"");
    const std::string name = item["viewport"].get<std::string>();
    check(name, item);
    return add(name);
}

void ViewportItems::check(const std::string& name, const json& item) {
    const std::string who = "the viewport \"" + name + "\"";
    if (item.contains("rot"))
        throw std::runtime_error(who + " cannot rotate, remove \"rot:\"");
    if (item.contains("alpha"))
        throw std::runtime_error(who + " cannot be transparent, remove \"alpha:\" and write it on its objects");
    if (item.contains("follow"))
        throw std::runtime_error(who + " cannot have \"follow:\". To follow a point, write \"follow:\" on \"- camera: " + name + "\", with \"in: " + name + "\"");
    if (item.contains("on"))
        throw std::runtime_error(who + " cannot be pasted on a plane, remove \"on:\" and use \"at:\"");
    if (item.contains("transform") || item.contains("no_shadow"))
        throw std::runtime_error(who + " is a rectangle of the slide. Write \"transform:\" and \"no_shadow\" on its objects");
    if (item.contains("resolution") && !(item.contains("at") && item["at"].is_array()))
        throw std::runtime_error(who + " : \"resolution:\" goes with \"at: [x, y]\". At a label, the label has the size, "
                                       "press B and drag a border to change it");
    if (name == "main" && item.contains("background"))
        throw std::runtime_error("\"main\" is the full scene and has the background of the slide, use \"- background:\"");
}

void ViewportItems::applyOptions(SlideManager& show, const ViewportPtr& v, const json& item, const StateInSlide* before) {
    StateInSlide& sis = show.getLastSlide().at(v);
    if (before) {
        sis.look = before->look;
        sis.extent = before->getExtent();
    }
    if (item.contains("resolution")) {
        const vec2 r = readVec2(item["resolution"], "resolution");
        if (r(0) <= 0 || r(1) <= 0)
            throw std::runtime_error("\"resolution:\" of the viewport \"" + v->getName() + "\" needs two positive numbers");
        // a size written as a fraction of the slide would be invisible
        if (r(0) < 10 || r(1) < 10)
            throw std::runtime_error("\"resolution:\" of the viewport \"" + v->getName() + "\" is a size in pixels, such as [900, 700]. " + item["resolution"].dump() + " is too small");
        // a slide is 1080 high
        sis.extent = vec2(r(0) / (1080 * Canvas::aspect), r(1) / 1080);
    }
    if (item.contains("depth"))
        v->setOrder(item["depth"].get<int>());
    if (!item.contains("background") && !item.contains("color") && !item.contains("thickness"))
        return;
    ViewportLook look = sis.look ? *sis.look : ViewportLook();
    if (item.contains("background"))
        look.background = readColor(item["background"], glm::vec4(1));
    if (item.contains("color"))
        look.line = readColor(item["color"], glm::vec4(0, 0, 0, 1));
    if (item.contains("thickness")) {
        look.thickness = item["thickness"].get<scalar>();
        if (!look.line)
            look.line = Color(0, 0, 0, 1);
    }
    sis.look = std::make_shared<const ViewportLook>(look);
}

} // namespace slope
