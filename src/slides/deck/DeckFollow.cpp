// Reads the "follow:" of 2D items, arrows and cameras.
#include "slides/deck/DeckLoader.h"
#include "content/authoring/Params.h"
#include "content/authoring/Snippet.h"
#include "content/polyscope_primitives/PolyscopePrimitive.h"
#include "content/screen_primitives/gpu/Shader.h"
#include <spdlog/spdlog.h>

namespace slope {

// A 3 component value is a world position in the scene. A 2 component one is a
// screen position, unless an "<item>." prefix names a shader, and then it is a
// point of that shader's world space. Nothing is ever inferred.
std::function<vec2()> DeckLoader::resolveFollow(const std::string& spec) {
    // a registered placer is already a screen position
    auto reg = placer_registry.find(spec);
    if (reg != placer_registry.end())
        return reg->second;

    // "<viewport>.<name>" is a 3D point seen by this viewport
    if (auto dot = spec.rfind('.'); dot != std::string::npos) {
        const std::string prefix = spec.substr(0, dot);
        if (viewports.find(prefix) || (prefix == "main" && !named.count(prefix))) {
            findNamed(prefix); // refuses the name of both an item and a viewport
            return inViewport(resolvePoint(spec.substr(dot + 1), spec), resolveViewport(prefix), spec);
        }
    }

    // "<item>.<name>" only when the prefix really names an item, so a
    // parameter with a dot in its name is still read whole
    std::string id, var = spec;
    if (auto dot = spec.rfind('.'); dot != std::string::npos && named.count(spec.substr(0, dot))) {
        id = spec.substr(0, dot);
        var = spec.substr(dot + 1);
    }

    ShaderPtr sh;
    if (!id.empty()) {
        sh = std::dynamic_pointer_cast<Shader>(resolve(id));
        if (!sh)
            throw std::runtime_error("\"follow: " + spec + "\" : item \"" + id + "\" is not a "
                                                                                 "shader, so it has no world space to read \"" +
                                     var + "\" in");
        if (!sh->hasView())
            throw std::runtime_error("\"follow: " + spec + "\" : shader \"" + id + "\" has no \"view:\", so it has no world points");
    }

    // A parameter has a known width, so everything wrong can be said right now.
    // A snippet variable only reveals its width when it is read.
    if (int n = Params::components(var); n > 0) {
        if (n != 2 && n != 3)
            throw std::runtime_error("\"follow: " + spec + "\" : parameter \"" + var + "\" has " + std::to_string(n) + " components, and a point to follow "
                                                                                                                       "needs 2 (screen, or a shader's world space) or 3 (the "
                                                                                                                       "3D scene)");
        if (n == 3) {
            if (sh)
                throw std::runtime_error("\"follow: " + spec + "\" : \"" + var + "\" is a 3D "
                                                                                 "point, always in the scene's world space; drop the \"" +
                                         id + ".\"");
            return [var] {
                scalar p[4] = {0, 0, 0, 0};
                Params::read(var, p);
                return WorldToScreen(vec(p[0], p[1], p[2]));
            };
        }
        std::function<vec2()> p2 = [var] {
            scalar p[4] = {0, 0, 0, 0};
            Params::read(var, p);
            return vec2(p[0], p[1]);
        };
        return sh ? sh->tracker(p2) : p2;
    }

    if (!Snippet::provides(var)) {
        std::string hint;
        if (auto dot = var.rfind('.'); dot != std::string::npos && (Snippet::provides(var.substr(dot + 1)) || Params::components(var.substr(dot + 1)) > 0))
            hint = ". No viewport or shader above this item is called \"" + var.substr(0, dot) + "\"";
        throw std::runtime_error("\"follow: " + spec + "\" : no snippet variable, parameter or "
                                                       "registered placer called \"" +
                                 var + "\"" + hint);
    }
    auto said = std::make_shared<bool>(false);
    return [var, spec, sh, said]() -> vec2 {
        // before the first frame nothing has been evaluated, so say nothing
        if (!Snippet::ready())
            return vec2(0.5, 0.5);
        auto v = Snippet::get(var);
        if (v.n == 3) {
            if (sh && !*said) {
                *said = true;
                spdlog::error("\"follow: {}\" : \"{}\" is a 3D point, always in the scene's "
                              "world space, not a shader's",
                              spec, var);
            }
            return WorldToScreen(v.v3());
        }
        if (v.n == 2)
            return sh ? sh->worldToScreen(v.v2()) : v.v2();
        if (!*said) {
            *said = true;
            spdlog::error("\"follow: {}\" : no snippet variable, parameter or registered "
                          "placer called \"{}\"",
                          spec, var);
        }
        return vec2(0.5, 0.5);
    };
}

bool DeckLoader::knowsObject(const std::string& name) const {
    return named.count(name) || instantiated_objects.count(name) || object_registry.count(name) || instantiated_groups.count(name) || group_registry.count(name);
}

PolyscopePrimitivePtr DeckLoader::findSceneObject(const std::string& name) const {
    auto scene = [](const PrimitivePtr& p) -> PolyscopePrimitivePtr {
        auto pp = std::dynamic_pointer_cast<PolyscopePrimitive>(p);
        return pp && pp->vertexCount() > 0 ? pp : nullptr;
    };
    if (auto it = named.find(name); it != named.end())
        if (auto pp = scene(it->second))
            return pp;
    if (auto it = instantiated_objects.find(name); it != instantiated_objects.end())
        if (auto pp = scene(it->second.first))
            return pp;
    // a group's first structure with vertices, the mesh its quantities sit on
    if (auto it = instantiated_groups.find(name); it != instantiated_groups.end())
        for (const auto& [ptr, sis] : it->second.buffer)
            if (auto pp = scene(ptr))
                return pp;
    return nullptr;
}

std::function<std::optional<vec>()> DeckLoader::resolveVertex(const json& spec) {
    if (!spec.is_object() || !spec.contains("object") || !spec.contains("vertex"))
        throw std::runtime_error("\"follow:\" is a name, or {object: <name>, vertex: <index>}, got " + spec.dump());
    for (const auto& [key, val] : spec.items())
        if (key != "object" && key != "vertex")
            throw std::runtime_error("\"follow:\" : unknown key \"" + key + "\", a vertex is {object: <name>, vertex: <index>}");
    if (!spec["object"].is_string())
        throw std::runtime_error("\"follow:\" : \"object\" is the name of a scene item, got " + spec["object"].dump());
    if (!spec["vertex"].is_number_integer() || spec["vertex"].get<long long>() < 0)
        throw std::runtime_error("\"follow:\" : \"vertex\" is an index from 0, got " + spec["vertex"].dump());

    const std::string object = spec["object"];
    const size_t vertex = spec["vertex"].get<size_t>();
    if (!knowsObject(object))
        throw std::runtime_error("\"follow:\" : no item or registered object called \"" + object + "\"");

    // looked up every frame, the object being rebuilt on a reload
    auto said = std::make_shared<bool>(false);
    return [this, object, vertex, said]() -> std::optional<vec> {
        const auto pp = findSceneObject(object);
        if (pp && vertex < pp->vertexCount())
            return pp->worldVertex(vertex);
        if (!*said) {
            *said = true;
            if (!pp)
                spdlog::error("\"follow: {{object: {}}}\" : \"{}\" is not a mesh, point, point cloud or curve", object, object);
            else
                spdlog::error("\"follow: {{object: {}, vertex: {}}}\" : \"{}\" has {} vertices", object, vertex, object, pp->vertexCount());
        }
        return std::nullopt;
    };
}

ViewportPtr DeckLoader::resolveViewport(const json& name) const {
    if (!name.is_string())
        throw std::runtime_error("\"follow:\" : \"in\" is the name of one viewport, got " + name.dump());
    if (name == "main")
        return nullptr;
    if (const auto v = viewports.find(name))
        return v;
    throw std::runtime_error("\"follow:\" : no viewport called " + name.dump() + " above this item. An object with \"in: " + name.get<std::string>() + "\" creates it");
}

std::function<vec2()> DeckLoader::inViewport(const std::function<std::optional<vec>()>& point, const ViewportPtr& v, const std::string& spec) {
    auto missed = std::make_shared<int>(0);
    return [point, v, spec, missed]() -> vec2 {
        const auto p = point();
        if (!p)
            return vec2(0.5, 0.5);
        const auto on_slide = v ? v->toSlide(*p) : WorldToScreen(*p);
        // a new viewport can miss the first frame
        if (!on_slide && ++*missed == 10)
            spdlog::error("\"follow: {}\" : the viewport \"{}\" is not on this slide", spec, v->getName());
        return on_slide ? *on_slide : vec2(0.5, 0.5);
    };
}

std::function<vec2()> DeckLoader::resolveFollow(const json& spec) {
    if (spec.is_string())
        return resolveFollow(spec.get<std::string>());
    json vertex = spec;
    if (spec.is_object() && spec.contains("in")) {
        vertex.erase("in");
        return inViewport(resolveVertex(vertex), resolveViewport(spec["in"]), spec.dump());
    }
    auto said = std::make_shared<bool>(false);
    return [this, point = resolveVertex(vertex), object = spec.value("object", std::string()), said]() -> vec2 {
        const auto p = point();
        if (!p)
            return vec2(0.5, 0.5);
        if (!Viewport::used())
            return WorldToScreen(*p);
        const auto v = findSceneObject(object)->shownIn();
        if (!v && !*said) {
            *said = true;
            spdlog::error("\"follow: {{object: {}}}\" : \"{}\" is in several viewports, add \"in:\" with the name of one", object, object);
        }
        return (v ? v->toSlide(*p) : std::nullopt).value_or(vec2(0.5, 0.5));
    };
}

std::function<std::optional<vec>()> DeckLoader::resolvePoint(const json& spec, const std::string& shown) {
    if (!spec.is_string())
        return resolveVertex(spec);
    const std::string name = spec;
    const std::string who = "\"follow: " + (shown.empty() ? name : shown) + "\" : ";
    if (const int n = Params::components(name); n > 0) {
        if (n != 3)
            throw std::runtime_error(who + "it needs a 3D point, but the parameter \"" + name + "\" has " + std::to_string(n) + " components");
        return [name]() -> std::optional<vec> {
            scalar p[4] = {0, 0, 0, 0};
            Params::read(name, p);
            return vec(p[0], p[1], p[2]);
        };
    }
    if (!Snippet::provides(name))
        throw std::runtime_error(who + "no snippet variable or parameter called \"" + name + "\"" +
                                 (knowsObject(name) ? ". To follow a vertex of this object, write {object: " + name + ", vertex: 0}" : ""));
    auto said = std::make_shared<bool>(false);
    return [name, who, said]() -> std::optional<vec> {
        // nothing is evaluated before the first frame
        if (!Snippet::ready())
            return std::nullopt;
        const auto v = Snippet::get(name);
        if (v.n == 3)
            return v.v3();
        if (!*said) {
            *said = true;
            spdlog::error("{}it needs a 3D point, so the snippet must return a vec3", who);
        }
        return std::nullopt;
    };
}

} // namespace slope
