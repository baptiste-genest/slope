#include "slides/deck/items/DeckItem.h"
#include "slides/deck/items/DeckText.h"
#include <algorithm>
#include "spdlog/spdlog.h"
#include <exception>
#include <map>

namespace slope {

int& deckLine() {
    static int line = 0;
    return line;
}
int& deckErrorLine() {
    static int line = 0;
    return line;
}

std::string deckWhere() {
    return deckLine() > 0 ? " (line " + std::to_string(deckLine()) + ")" : "";
}

DeckLineScope::DeckLineScope(int line) : prev(deckLine()), thrown(std::uncaught_exceptions()) {
    if (line > 0)
        deckLine() = line;
}

DeckLineScope::~DeckLineScope() {
    if (std::uncaught_exceptions() > thrown && deckErrorLine() == 0)
        deckErrorLine() = deckLine();
    deckLine() = prev;
}

const std::set<std::string>& placementFields() {
    static const std::set<std::string> f =
        {"id", "at", "on", "two_sided", "follow", "offset", "alpha", "rot", "zoom", "depth",
         "below", "above", "right_of", "left_of", "padding", "group"};
    return f;
}

const std::set<std::string>& deckTopLevelKeys() {
    static const std::set<std::string> k = {"slides", "template", "config", "snippets", "preamble", "commands", "latex"};
    return k;
}

const std::vector<ItemSpec>& itemSpecs() {
    // built in the order DeckLoader::addItem dispatches : the items that drive
    // the slide first, then the scene, and the screen items last, which is
    // also the loader's fallback branch
    static const std::vector<ItemSpec> specs = [] {
        std::vector<ItemSpec> all;
        for (auto* family : {customItemSpecs, sceneItemSpecs,
                             textItemSpecs, mediaItemSpecs, shaderItemSpecs,
                             plotItemSpecs})
            for (auto& spec : family()) {
                // screen items share the placement keys rather than repeat them
                if (spec.kind == ItemSpec::Kind::Screen)
                    spec.fields.insert(placementFields().begin(), placementFields().end());
                all.push_back(std::move(spec));
            }
        return all;
    }();
    return specs;
}

const ItemSpec* findItemSpec(const json& item) {
    std::vector<const ItemSpec*> found;
    for (const auto& spec : itemSpecs())
        if (item.contains(spec.type))
            found.push_back(&spec);
    if (found.size() <= 1)
        return found.empty() ? nullptr : found.front();
    // a type key that another match takes as a field is that field, like "board" on a plot
    std::vector<const ItemSpec*> kept;
    for (const auto* s : found)
        if (std::none_of(found.begin(), found.end(),
                         [&](const ItemSpec* o) { return o != s && o->fields.count(s->type); }))
            kept.push_back(s);
    if (kept.size() == 1)
        return kept.front();
    std::string types;
    for (const auto* s : found)
        types += (types.empty() ? "" : ", ") + s->type;
    throw std::runtime_error("an item cannot be several things at once (" + types + "), keep one");
}

std::string screenItemTypes() {
    std::string list;
    for (const auto& spec : itemSpecs())
        if (spec.kind == ItemSpec::Kind::Screen)
            list += (list.empty() ? "" : "/") + spec.type;
    return list;
}

// ", did you mean ...?" when a key of the item looks like this one.
static std::string suggestion(const std::string& key, const ItemSpec& spec) {
    std::vector<std::string> keys(spec.fields.begin(), spec.fields.end());
    if (spec.type == "arrow")
        keys.insert(keys.end(), arrowFields().begin(), arrowFields().end());
    const std::string near = DeckText::closest(key, keys);
    return near.empty() ? "" : ", did you mean \"" + near + "\"?";
}

void warnUnknownKeys(const json& item) {
    const ItemSpec* spec = findItemSpec(item);
    if (!spec)
        return;
    if (item.contains("in") && !spec->fields.count("in"))
        throw std::runtime_error("\"in:\" places an object of the 3D scene in a viewport, and \"" + spec->type +
                                 "\" is not one. Place it next to the viewport, as in \"below: left\"");
    // "arrow: id" or a bare "arrow:" takes its fields beside it, "arrow: {...}" inside
    const bool flat_arrow = spec->type == "arrow" && !item["arrow"].is_object();
    for (const auto& [key, val] : item.items())
        if (key != spec->type && !spec->fields.count(key) && !(flat_arrow && arrowFields().count(key)))
            deckWarn("ignored key \"{}\" on a \"{}\" item{}", key, spec->type, suggestion(key, *spec));
}

} // namespace slope
