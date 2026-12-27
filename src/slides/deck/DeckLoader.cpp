#include "content/config/ReloadErrors.h"
#include "content/authoring/Snippet.h"
#include "slides/deck/DeckLoader.h"
#include "content/screen_primitives/text/Code.h"
#include "content/screen_primitives/text/Algorithm.h"
#include "slides/deck/items/DeckItem.h"
#include "slides/deck/items/ShaderItem.h"
#include "slides/deck/items/JsonRead.h"
#include "slides/deck/items/ProjectNames.h"
#include "slides/core/Slideshow.h"
#include "slides/ui/FileEditor.h"
#include "slides/ui/NewProject.h"
#include "content/screen_primitives/text/LateX.h"
#include "content/screen_primitives/shapes/Shape2D.h"
#include "content/screen_primitives/shapes/Stack2D.h"
#include "content/screen_primitives/gpu/Shader.h"
#include "content/authoring/Params.h"
#include "content/polyscope_primitives/PolyscopePrimitive.h"
#include "content/polyscope_primitives/CameraView.h"
#include "spdlog/spdlog.h"
#include "yaml-cpp/yaml.h"
#include <regex>
#include <spdlog/spdlog.h>

namespace slope {

// Reports a deck error, and opens the editor at its line when the message names one.
static void reportDeckError(const path& deck, const std::string& msg) {
    ReloadErrors::report(deck, "deck", msg);
    const auto at = msg.rfind("(line ");
    if (at == std::string::npos)
        return;
    const int line = std::atoi(msg.c_str() + at + 6);
    if (line > 0)
        FileEditor::showLine(deck, line);
}

// the manifest is authored in YAML (lighter to edit, no backslash escaping)
// but converted to json internally
static json yamlToJson(const YAML::Node& node) {
    switch (node.Type()) {
    case YAML::NodeType::Null:
        return nullptr;
    case YAML::NodeType::Scalar: {
        bool b;
        long long i;
        double d;
        if (YAML::convert<bool>::decode(node, b) && node.Tag() != "!")
            return b;
        if (YAML::convert<long long>::decode(node, i) && node.Tag() != "!")
            return i;
        if (YAML::convert<double>::decode(node, d) && node.Tag() != "!")
            return d;
        return node.as<std::string>();
    }
    case YAML::NodeType::Sequence: {
        json arr = json::array();
        for (const auto& child : node)
            arr.push_back(yamlToJson(child));
        return arr;
    }
    case YAML::NodeType::Map: {
        json obj = json::object();
        for (const auto& kv : node)
            obj[kv.first.as<std::string>()] = yamlToJson(kv.second);
        return obj;
    }
    default:
        return nullptr;
    }
}

// the line of every node, keyed by the address of its json twin
static void indexLines(const YAML::Node& n, const json& j, std::unordered_map<const json*, int>& out) {
    out[&j] = n.Mark().line + 1;
    if (n.IsSequence() && j.is_array()) {
        size_t i = 0;
        for (const auto& c : n)
            if (i < j.size())
                indexLines(c, j[i++], out);
    } else if (n.IsMap() && j.is_object()) {
        for (const auto& kv : n) {
            auto it = j.find(kv.first.as<std::string>());
            if (it != j.end())
                indexLines(kv.second, *it, out);
        }
    }
}

DeckLoader::DeckLoader() {}
DeckLoader::~DeckLoader() {}

void DeckLoader::init(path deck_file) {
    source_path = formatPath(deck_file);
    FileEditor::registerExtra(source_path);
    Latex::default_origin = source_path;
    parse();
    // This is done early so C++ formulas made before the first build get the macros. A failure is reported by the build.
    try {
        loadLatexResources();
    } catch (const std::exception&) {
    }
    source_last_modified = std::filesystem::last_write_time(source_path);
    latex_generation = LatexLoader::generation;
    initialized = true;
}

// latex resources are chosen by the top-level "commands" (tex prefix) and
// "latex" (definitions file) keys, defaulting to the project conventions
// commands.tex / latex.json when present
void DeckLoader::loadLatexResources() {
    // A file that is named must exist, and the editor then offers to create it. A default file is optional.
    auto pick = [&](const char* key, const char* fallback) -> std::string {
        if (source.is_object() && source.contains(key)) {
            if (!source[key].is_string())
                throw std::runtime_error("\"" + std::string(key) + "\" takes a file name");
            std::string f = source[key];
            if (!io::file_exists(formatPath(f)))
                ReloadErrors::missingFile(formatPath(f), "deck file references missing \"" + std::string(key) + "\" file " + f);
            return f;
        }
        return io::file_exists(formatPath(fallback)) ? fallback : "";
    };
    // run at every build, so an edited or renamed file is taken without a restart
    if (auto f = pick("commands", "commands.tex"); f != commands_file) {
        if (!commands_file.empty()) {
            Latex::RemoveFileFromPrefix(commands_file);
            commands_file.clear();
            Latex::rebuildContext();
        }
        if (!f.empty())
            Latex::AddFileToPrefix(f);
        commands_file = f;
        Latex::RegenerateAll();
    }
    if (auto f = pick("latex", "latex.json"); f != "")
        if (!LatexLoader::initialized || LatexLoader::source_path != path(formatPath(f)))
            LatexLoader::Init(f);
}

void DeckLoader::init(const std::string& project_name, path deck_file, int argc, char** argv) {
    // without a deck, a window creates one first
    NewProject::Args args(argv, argv + argc);
    std::vector<char*> pointers;
    if (NewProject::needed(args, deck_file)) {
        Slideshow::openWindow();
        const auto folder = NewProject::ask(args, deck_file);
        if (!folder)
            std::exit(0);
        args = NewProject::withFolder(args, *folder);
        next_command = NewProject::command(args);
        for (auto& a : args)
            pointers.push_back(a.data());
        argc = int(pointers.size());
        pointers.push_back(nullptr);
        argv = pointers.data();
    }

    owned_show = std::make_unique<Slideshow>();
    owned_show->init(project_name, argc, argv);
    if (owned_show->helpWanted())
        return;
    if (Options::ExportMode && !io::file_exists(formatPath(deck_file))) {
        std::cerr << "There is no deck file " << formatPath(deck_file) << std::endl;
        std::exit(1);
    }
    init(deck_file);
}

Slideshow& DeckLoader::slideshow() {
    if (!owned_show)
        throw std::runtime_error("DeckLoader does not own a slideshow "
                                 "(use init(project, deck, argc, argv))");
    return *owned_show;
}

void DeckLoader::run() {
    auto& show = slideshow();
    if (!show.helpWanted()) {
        // an export has to fail, a live show opens anyway so the deck can be fixed in it
        if (Options::ExportMode)
            build(show);
        else
            show.recompose([this](SlideManager& sm) {
                try {
                    build(sm);
                } catch (const std::exception& e) {
                    reportDeckError(source_path, e.what());
                    throw;
                }
            },
                           {}, {});
        show.onFrame = [this, &show] { hotReload(show); };
    }
    show.run();
    if (!next_command.empty())
        std::cout << "\nTo open this deck again, run\n\n    " << next_command << "\n" << std::endl;
}

void DeckLoader::registerObject(const std::string& name, const ObjectFactory& factory) {
    object_registry[name] = factory;
}

void DeckLoader::registerPlacer(const std::string& name, const std::function<vec2()>& placer) {
    placer_registry[name] = placer;
}

void DeckLoader::registerObject(const std::string& name, const PrimitiveInSlide& pis) {
    instantiated_objects[name] = pis;
}

void DeckLoader::registerObject(const std::string& name, const PrimitiveFactory& factory) {
    object_registry[name] = [factory]() -> PrimitiveInSlide {
        return {factory(), StateInSlide()};
    };
}

void DeckLoader::registerObject(const std::string& name, PrimitivePtr ptr) {
    instantiated_objects[name] = {ptr, StateInSlide()};
}

void DeckLoader::registerObject(const std::string& name, const GroupFactory& factory) {
    group_registry[name] = factory;
}

void DeckLoader::registerObject(const std::string& name, const PrimitiveGroup& group) {
    instantiated_groups[name] = group;
}

DeckLoader::Registry DeckLoader::takeRegistry() {
    Registry r{std::move(object_registry), std::move(group_registry), std::move(instantiated_objects),
               std::move(instantiated_groups), std::move(placer_registry)};
    object_registry.clear();
    group_registry.clear();
    instantiated_objects.clear();
    instantiated_groups.clear();
    placer_registry.clear();
    return r;
}

void DeckLoader::restoreRegistry(Registry r) {
    object_registry = std::move(r.object_factories);
    group_registry = std::move(r.group_factories);
    instantiated_objects = std::move(r.objects);
    instantiated_groups = std::move(r.groups);
    placer_registry = std::move(r.placers);
}

void DeckLoader::watchFiles(const std::string& key, const std::vector<path>& files, std::function<bool()> reload) {
    Watcher& w = watchers[key];
    std::map<path, std::filesystem::file_time_type> times;
    for (const auto& f : files) {
        auto it = w.files.find(f);
        std::error_code ec;
        times[f] = it != w.files.end() ? it->second : std::filesystem::last_write_time(f, ec);
    }
    w.files = std::move(times);
    w.reload = std::move(reload);
}

bool DeckLoader::watchedFilesReloaded() {
    static auto last_refresh = Time::now();
    if (watchers.empty() || TimeFrom(last_refresh) < 0.2)
        return false;
    last_refresh = Time::now();
    bool rebuild = false;
    for (auto& [key, w] : watchers) {
        bool changed = false;
        for (auto& [file, time] : w.files) {
            std::error_code ec;
            auto t = std::filesystem::last_write_time(file, ec);
            if (!ec && time < t) {
                time = t;
                changed = true;
            }
        }
        // the reload may watch other files, so the watcher is looked up again after it
        if (changed) {
            auto reload = w.reload;
            rebuild |= reload && reload();
        }
    }
    return rebuild;
}

// Reads a deck file. It adds ": true" after a flag, because yaml needs a value.
static std::string deckText(const path& file) {
    static const std::regex flag(R"(^(\s+(?:- )?(?:only_here|no_shadow))\s*(#.*)?$)");
    std::ifstream in(file);
    std::string text, line;
    while (std::getline(in, line))
        text += std::regex_replace(line, flag, "$1: true $2") + "\n";
    return text;
}

void DeckLoader::parse() {
    if (!io::file_exists(source_path))
        throw std::runtime_error("did not find deck file " + source_path.string());
    try {
        const YAML::Node root = YAML::Load(deckText(source_path));
        source = yamlToJson(root);
        line_of.clear();
        indexLines(root, source, line_of);
    } catch (const YAML::Exception& e) {
        std::string msg = "invalid yaml in deck file " + source_path.string() + " : " + e.what();
        if (!e.mark.is_null())
            msg += " (line " + std::to_string(e.mark.line + 1) + ")";
        throw std::runtime_error(msg);
    }
}

bool DeckLoader::sourceModified() {
    // checked often, the deck being what the author saves to see a change
    static auto last_refresh = Time::now();
    if (TimeFrom(last_refresh) < 0.05)
        return false;
    last_refresh = Time::now();
    try {
        auto last_write = std::filesystem::last_write_time(source_path);
        if (source_last_modified < last_write) {
            source_last_modified = last_write;
            parse();
            source_unparsed = false;
            return true;
        }
    } catch (std::exception& e) {
        source_unparsed = true;
        spdlog::warn("deck file unavailable or invalid: {}", e.what());
        reportDeckError(source_path, e.what());
    }
    return false;
}

bool DeckLoader::camerasModified() {
    static auto last_refresh = Time::now();
    if (TimeFrom(last_refresh) < 0.2)
        return false;
    last_refresh = Time::now();

    std::vector<std::string> changed;
    for (const auto& [key, entry] : camera_cache) {
        try {
            if (entry.last_modified < std::filesystem::last_write_time(entry.file))
                changed.push_back(key);
        } catch (const std::exception&) {
        }
    }
    // dropped entries are recreated (re-reading the file) at next build
    for (const auto& key : changed)
        camera_cache.erase(key);
    return !changed.empty();
}

void DeckLoader::hotReload(Slideshow& show) {
    if (!initialized)
        return;
    // a file the last build missed was just created, so the deck is read and built again
    for (const auto& p : ReloadErrors::missingFiles())
        if (std::error_code ec; std::filesystem::exists(p, ec)) {
            source_last_modified = std::filesystem::file_time_type::min();
            break;
        }
    bool deck_changed = sourceModified();
    bool cams_changed = camerasModified();
    bool files_changed = watchedFilesReloaded();
    // a "load:" of a key the json did not have fails the build, so a fixed
    // json has to rebuild the deck and not only refresh the latex content
    bool latex_changed = LatexLoader::generation != latex_generation;
    latex_generation = LatexLoader::generation;
    if (!deck_changed && !cams_changed && !latex_changed && !files_changed)
        return;
    // saving the deck is what asks for a name, and the rebuild below can take
    // a latex compile, so the paste is ready before any of that starts
    if (Options::AutoSuggest && deck_changed)
        show.copyLabelSuggestion(true);

    spdlog::info("{} changed, rebuilding slides...",
                 deck_changed ? "deck file" : (cams_changed ? "camera view" : (files_changed ? "watched file" : "latex source")));
    // a fixed formula's old, broken Latex primitive lingers forever in Primitive::primitives
    const std::set<PrimitivePtr> previously_used = used_primitives;
    ReloadErrors::clearMissing();
    const bool ok = show.recompose(
        [this](SlideManager& sm) {
            try {
                build(sm);
            } catch (const std::exception& e) {
                reportDeckError(source_path, e.what());
                throw;
            }
        },
        used_primitives,
        [this](SlideManager& sm) {
            if (last_good_source.is_null())
                return;
            spdlog::warn("deck: keeping the last version that built");
            source = last_good_source;
            line_of.clear(); // its items are copies, at other addresses
            build(sm);
        });
    if (ok) {
        // a camera or latex rebuild ran on the old source, the yaml error still stands
        if (!source_unparsed)
            ReloadErrors::clear(source_path, "deck");
        bool dropped_latex_error = false;
        std::set<PrimitivePtr> dropped_polyscope;
        // given once by the code, so kept when the deck stops using them
        std::set<PrimitivePtr> given;
        for (const auto& [name, pis] : instantiated_objects)
            if (!object_registry.count(name))
                given.insert(pis.first);
        for (const auto& [name, group] : instantiated_groups)
            if (!group_registry.count(name))
                for (const auto& [ptr, sis] : group.buffer)
                    given.insert(ptr);
        for (const auto& p : previously_used) {
            if (used_primitives.count(p) || given.count(p))
                continue;
            if (auto l = std::dynamic_pointer_cast<Latex>(p); l && !l->compile_error.empty()) {
                l->compile_error.clear();
                dropped_latex_error = true;
            }
            if (auto poly = std::dynamic_pointer_cast<PolyscopePrimitive>(p)) {
                poly->unregisterFromPolyscope();
                dropped_polyscope.insert(p);
            }
        }
        forgetPrimitives(dropped_polyscope);
        if (dropped_latex_error)
            Latex::PublishErrors();
    }

    LabelAnchor::takeFreshLabels();
}

PrimitivePtr DeckLoader::cached(const std::string& key, const std::function<PrimitivePtr()>& create) {
    auto it = primitive_cache.find(key);
    if (it != primitive_cache.end())
        return it->second;
    auto ptr = create();
    primitive_cache[key] = ptr;
    return ptr;
}

// every cache that outlives a build has to let go, or the next one hands back a
// primitive whose polyscope structure was taken off
void DeckLoader::forgetPrimitives(const std::set<PrimitivePtr>& gone) {
    if (gone.empty())
        return;
    for (auto it = primitive_cache.begin(); it != primitive_cache.end();)
        it = gone.count(it->second) ? primitive_cache.erase(it) : std::next(it);
    for (auto it = instantiated_objects.begin(); it != instantiated_objects.end();)
        it = gone.count(it->second.first) ? instantiated_objects.erase(it) : std::next(it);
    for (auto it = instantiated_groups.begin(); it != instantiated_groups.end();) {
        bool holds_one = false;
        for (const auto& [ptr, sis] : it->second.buffer)
            holds_one = holds_one || gone.count(ptr);
        it = holds_one ? instantiated_groups.erase(it) : std::next(it);
    }
}

// an "id:" names a primitive like a C++ variable, so the rank identifies the rest
PrimitivePtr DeckLoader::cachedItem(const json& item, const std::string& key,
                                    const std::function<PrimitivePtr()>& create) {
    std::string cache_key = "id=" + item.value("id", std::string()) + ":" + key;
    if (!item.contains("id"))
        cache_key += "#" + std::to_string(occurrences[key]++);
    return cached(cache_key, create);
}

PrimitivePtr DeckLoader::resolve(const std::string& name) const {
    auto found = findNamed(name);
    if (!found)
        throw std::runtime_error("deck references unknown item \"" + name + "\" (declared later, or missing an id?)");
    return found;
}

PrimitivePtr DeckLoader::findNamed(const std::string& name) const {
    const auto it = named.find(name);
    const PrimitivePtr viewport = viewports.find(name);
    if (it != named.end() && viewport)
        throw std::runtime_error("\"" + name + "\" is the name of an item and of a viewport. Give the item another "
                                 "name with \"id:\", or rename the viewport");
    return it != named.end() ? it->second : viewport;
}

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

ScreenPrimitivePtr DeckLoader::resolveScreen(const std::string& name) const {
    auto sp = std::dynamic_pointer_cast<ScreenPrimitive>(resolve(name));
    if (!sp)
        throw std::runtime_error("deck item \"" + name + "\" is not a screen primitive");
    return sp;
}

void DeckLoader::applyDeckConfig() {
    // an absent block, or a dropped key, resets that knob to its compiled default
    const json empty = json::object();
    const json& cfg = (source.is_object() && source.contains("config"))
                          ? source["config"]
                          : empty;
    if (!cfg.is_object())
        throw std::runtime_error("\"config\" must be a map of settings");

    Options::TitleScale = cfg.value("title_scale", Options::DefaultTitleScale);
    Options::DefaultLatexScale = cfg.value("latex_scale", Options::DefaultLatexScaleValue);
    Options::DefaultBoxRoundness = cfg.value("box_roundness",
                                             (double)Options::DefaultBoxRoundnessValue);

    // "margin" is one number (both axes) or [x, y]
    const scalar dm = Options::DefaultScreenMargin;
    if (!cfg.contains("margin"))
        Options::ScreenMargin = vec2(dm, dm);
    else if (cfg["margin"].is_number()) {
        scalar m = cfg["margin"].get<scalar>();
        Options::ScreenMargin = vec2(m, m);
    } else
        Options::ScreenMargin = readVec2(cfg["margin"], "margin");

    auto point = [&](const char* key, const vec2& def) {
        return cfg.contains(key) ? readVec2(cfg[key], key) : def;
    };
    TOP = point("top", placement_default::TOP);
    CENTER = point("center", placement_default::CENTER);
    BOTTOM = point("bottom", placement_default::BOTTOM);

    // top-level "preamble:", a string or list of inline latex prefix lines, on top of commands.tex
    TexObject preamble;
    if (source.is_object() && source.contains("preamble")) {
        const json& p = source["preamble"];
        if (p.is_string())
            preamble = p.get<std::string>();
        else if (p.is_array()) {
            for (const auto& line : p) {
                if (!line.is_string())
                    throw std::runtime_error("\"preamble\" list entries must be strings");
                preamble += line.get<std::string>() + "\n";
            }
        } else
            throw std::runtime_error("\"preamble\" must be a string or a list of strings");
    }
    Latex::SetDeckPrefix(preamble);
}

void DeckLoader::build(SlideManager& show) {
    deckErrorLine() = 0;
    try {
        buildImpl(show);
    } catch (const std::exception& e) {
        std::string msg = e.what();
        // yaml reads unquoted 2024, 1.5 or yes as a number or a boolean
        const bool unquoted = msg.find("type must be string, but is") != std::string::npos;
        if (unquoted)
            msg += ". A text written as a number or yes/no needs quotes, like \"2024\"";
        if (deckErrorLine() > 0 && msg.find("(line ") == std::string::npos)
            msg += " (line " + std::to_string(deckErrorLine()) + ")";
        if (msg == e.what())
            throw;
        throw std::runtime_error(msg);
    }
}

void DeckLoader::buildImpl(SlideManager& show) {
    if (!source.contains("slides") || !source["slides"].is_array())
        throw std::runtime_error("deck file must contain a top-level \"slides\" array");
    auto reserved = [](const std::string& key) {
        return deckTopLevelKeys().count(key) > 0;
    };
    std::vector<std::string> objects;
    for (const auto& [name, o] : object_registry) objects.push_back(name);
    for (const auto& [name, o] : instantiated_objects) objects.push_back(name);
    for (const auto& [name, o] : group_registry) objects.push_back(name);
    for (const auto& [name, o] : instantiated_groups) objects.push_back(name);
    ProjectNames::setObjects(std::move(objects));
    sun_items.clear();
    viewports.clear();
    applyDeckConfig();
    loadLatexResources();
    // read at every build, so a "snippets:" line added live is loaded. Loading is
    // idempotent, so a rebuild does not stack duplicates
    if (source.contains("snippets")) {
        const json& sn = source["snippets"];
        if (sn.is_string())
            Snippet::load(sn.get<std::string>());
        else if (sn.is_array())
            for (const auto& f : sn)
                Snippet::load(f.get<std::string>());
        else
            throw std::runtime_error("\"snippets\" must be a file name or a list of them");
    }
    // read here because the name can be a snippet
    sun_items.configure(source.contains("config") && source["config"].contains("sun") ? source["config"]["sun"] : json());
    deck_groups.clear();
    expanding.clear();
    collectors.clear();
    for (const auto& [key, val] : source.items())
        if (!reserved(key))
            declareGroup(key, val);
    // an arg named like a group would read as a second call
    for (const auto& [name, g] : deck_groups)
        for (const auto& [param, def] : g.params.items())
            if (deck_groups.count(param))
                throw std::runtime_error("group \"" + name + "\" has a param named like the "
                                                             "group \"" +
                                         param + "\", rename one");

    used_primitives.clear();
    occurrences.clear();
    named.clear();
    warned_names.clear();
    show.clearGroups();
    show.clearKeyframes();
    Code::ClearAllCues();
    Algorithm::ClearAllCues();
    ClearAllRestyles();

    // drop what an "object:" item no longer declares, and only that, the rest
    // of that shader's binds belong to its C++ owner
    for (auto& [object, declared] : object_uniforms)
        for (const auto& name : declared.second)
            declared.first->unset(name);
    object_uniforms.clear();

    const json* tmpl = nullptr;
    if (source.contains("template")) {
        if (!source["template"].is_array())
            throw std::runtime_error("\"template\" must be a list of items, like a frame");
        for (const auto& it : source["template"])
            if (it.is_string() && it == "step")
                throw std::runtime_error("a template cannot contain \"step\", it is "
                                         "added to the first step of every frame");
        tmpl = &source["template"];
    }
    // The template is built once and the same primitives are added again.
    // A template built at every frame would make new primitives, and every slide change would fade them out and in.
    std::vector<PrimitiveInSlide> template_items;
    bool template_built = false;

    bool first = true;
    // set by "- bonus", the frames after it are left out of the slide counter
    bool bonus = false;
    std::vector<int> frame_starts;
    // keyframes of skipped frames, with the index of their frame
    std::vector<std::pair<std::string, size_t>> skipped_keyframes;
    for (const auto& frame : source["slides"]) {
        if (frame.is_string() && frame == "bonus") {
            bonus = true;
            continue;
        }
        const json* items = nullptr;
        bool same_title = false;
        bool no_template = false;
        if (frame.is_array())
            items = &frame;
        else if (frame.is_object() && frame.contains("frame") && frame["frame"].is_array()) {
            items = &frame["frame"];
            same_title = frame.value("same_title", false);
            no_template = frame.value("no_template", false);
            // a skipped frame keeps its entry so the editor still counts it
            if (frame.value("skip", false)) {
                std::vector<std::string> names;
                collectKeyframes(*items, names);
                for (const auto& n : names)
                    skipped_keyframes.emplace_back(n, frame_starts.size());
                frame_starts.push_back(-1);
                continue;
            }
        } else
            throw std::runtime_error("each element of \"slides\" must be \"- frame:\" "
                                     "followed by a list of items, or \"- bonus\"");
        if (!first)
            show << (same_title ? newFrameSameTitle : newFrame);
        first = false;
        frame_starts.push_back(std::max(0, show.getNumberSlides() - 1));
        if (bonus)
            show.startBonusSlides(frame_starts.back());
        step_primitives.clear();
        if (tmpl && !no_template) {
            if (!template_built) {
                show.getLastSlide(); // the first frame has no slide until an item makes one
                const int slides_before = show.getNumberSlides();
                buildFrame(show, *tmpl);
                if (show.getNumberSlides() != slides_before)
                    throw std::runtime_error("the template uses a group with \"step\", it is "
                                             "added to the first step of every frame");
                template_items = show.getLastSlide().getDepthSorted();
                // a viewport that only came with its objects comes back with them
                std::erase_if(template_items, [&](const PrimitiveInSlide& pis) {
                    auto v = std::dynamic_pointer_cast<Viewport>(pis.first);
                    return v && !show.getLastSlide().named_viewports.count(v);
                });
                template_built = true;
            } else {
                for (const auto& [ptr, sis] : template_items)
                    show.addToLastSlide(ptr, sis);
            }
        }
        buildFrame(show, *items);
    }
    if (show.getNumberSlides() == 0)
        show.addSlide(Slide());
    // a skipped frame leads to the frame after it, or past the end
    for (int i = int(frame_starts.size()) - 1, next = show.getNumberSlides(); i >= 0; --i)
        if (frame_starts[i] < 0)
            frame_starts[i] = next;
        else
            next = frame_starts[i];
    // a frame that is shown wins over a skipped one with the same keyframe
    for (const auto& [name, f] : skipped_keyframes)
        show.markSkippedKeyframe(name, frame_starts[f]);
    show.setFrameStarts(source_path, std::move(frame_starts));
    // an id is a name too, and a suggestion clashing with one is unusable
    std::set<std::string> taken;
    for (const auto& [n, prim] : named)
        taken.insert(n);
    LabelAnchor::reserveNames(std::move(taken));
    if (!first_build_done) {
        LabelAnchor::takeFreshLabels();
        first_build_done = true;
    }
    last_good_source = source;
}

static bool isParamName(const std::string& s);

// Any other top level key is a group, which is a list of items or a map with "items"
// and optionally "params".
void DeckLoader::declareGroup(const std::string& name, const json& val) {
    DeckGroup g;
    if (val.is_array())
        g.items = val;
    else if (val.is_object() && val.contains("items") && val["items"].is_array()) {
        g.items = val["items"];
        for (const auto& [key, v] : val.items())
            if (key != "items" && key != "params")
                deckWarn("ignored key \"{}\" on group \"{}\"", key, name);
        if (val.contains("params")) {
            if (!val["params"].is_object())
                throw std::runtime_error("\"params\" of group \"" + name + "\" must be a map "
                                                                           "of name: default");
            g.params = val["params"];
        }
    } else {
        deckWarn("ignored top-level key \"{}\", a group is a list of items or a map "
                 "with \"items:\"",
                 name);
        return;
    }
    // "- name: value" is told apart from an item by its type key, so neither the group nor an argument can have one.
    auto isType = [](const std::string& key) {
        if (key == "step" || key == "background")
            return true;
        for (const auto& spec : itemSpecs())
            if (spec.type == key)
                return true;
        return false;
    };
    if (isType(name))
        throw std::runtime_error("group \"" + name + "\" has the name of an item type, rename it");
    for (const auto& [param, def] : g.params.items()) {
        if (!isParamName(param))
            throw std::runtime_error("param \"" + param + "\" of group \"" + name + "\" must be "
                                                                                    "letters, digits and _, not starting with a digit");
        if (isType(param))
            throw std::runtime_error("param \"" + param + "\" of group \"" + name + "\" has the "
                                                                                    "name of an item type, the call would read as that item");
    }
    for (const auto& reserved : {"id", "group"})
        if (g.params.contains(reserved))
            throw std::runtime_error("group \"" + name + "\" cannot take a param named \"" + reserved + "\"");
    deck_groups[name] = std::move(g);
}

const std::string* DeckLoader::groupCallOf(const json& item) const {
    // an item type wins, so a group may share its name with an item's other keys
    if (findItemSpec(item) || item.contains("background"))
        return nullptr;
    const std::string* found = nullptr;
    for (const auto& [key, val] : item.items()) {
        auto it = deck_groups.find(key);
        if (it == deck_groups.end())
            continue;
        if (found)
            throw std::runtime_error("an item calls two groups, \"" + *found + "\" and \"" + key + "\"");
        found = &it->first;
    }
    return found;
}

static bool isParamName(const std::string& s) {
    if (s.empty() || !(std::isalpha((unsigned char)s[0]) || s[0] == '_'))
        return false;
    for (char c : s)
        if (!(std::isalnum((unsigned char)c) || c == '_'))
            return false;
    return true;
}

// "$name" as a whole value keeps the arg's type, "${name}" goes inside a string.
// Names args does not hold are left as written, which is what keeps latex intact.
static json substituteArgs(const json& v, const json& args, const std::string& group) {
    if (v.is_object()) {
        json out = json::object();
        for (const auto& [key, x] : v.items())
            out[key] = substituteArgs(x, args, group);
        return out;
    }
    if (v.is_array()) {
        json out = json::array();
        for (const auto& x : v)
            out.push_back(substituteArgs(x, args, group));
        return out;
    }
    if (!v.is_string())
        return v;
    const std::string& s = v.get_ref<const std::string&>();
    if (s.size() > 1 && s[0] == '$' && isParamName(s.substr(1))) {
        if (args.contains(s.substr(1)))
            return args[s.substr(1)];
        // a whole "$word" is no latex, so it is a misspelt param
        deckWarn("\"{}\" in group \"{}\" names no param", s, group);
    }

    std::string out;
    size_t pos = 0;
    for (size_t open; (open = s.find("${", pos)) != std::string::npos;) {
        size_t close = s.find('}', open);
        if (close == std::string::npos)
            break;
        std::string name = s.substr(open + 2, close - open - 2);
        if (!isParamName(name) || !args.contains(name)) {
            out += s.substr(pos, open + 2 - pos);
            pos = open + 2;
            continue;
        }
        const json& a = args[name];
        out += s.substr(pos, open - pos);
        if (a.is_string())
            out += a.get<std::string>();
        else if (a.is_number() || a.is_boolean())
            out += a.dump();
        else
            throw std::runtime_error("group \"" + group + "\" puts \"" + name + "\" inside a "
                                                                                "string, which takes a text or a number, not " +
                                     a.dump());
        pos = close + 1;
    }
    out += s.substr(pos);
    return out;
}

static bool isIdName(const std::string& s) {
    if (s.empty())
        return false;
    for (char c : s)
        if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-'))
            return false;
    return true;
}

void DeckLoader::nameItem(const std::string& name, const PrimitivePtr& prim, bool explicit_id) {
    if (explicit_id && !name.empty()) {
        auto warnOnce = [&](const std::string& why) {
            if (warned_names.insert(name).second)
                deckWarn("the id \"{}\" {}, and a reference to it reads the last one. "
                         "Give them different ids",
                         name, why);
        };
        auto it = named.find(name);
        if (it != named.end() && it->second != prim)
            warnOnce("names two different items");
        else if (deck_groups.count(name) || group_registry.count(name) || instantiated_groups.count(name))
            warnOnce("is also the name of a group");
        else if (auto o = instantiated_objects.find(name); o != instantiated_objects.end() && o->second.first != prim)
            warnOnce("is also the name of a registered object");
        else if (object_registry.count(name) && !instantiated_objects.count(name))
            warnOnce("is also the name of a registered object");
    }
    named[name] = prim;
}

void DeckLoader::markUsed(const PrimitivePtr& ptr) {
    used_primitives.insert(ptr);
    for (auto* c : collectors)
        c->insert(ptr);
}

std::set<PrimitivePtr> DeckLoader::collect(const std::function<void()>& run) {
    std::set<PrimitivePtr> placed;
    collectors.push_back(&placed);
    try {
        run();
    } catch (...) {
        collectors.pop_back();
        throw;
    }
    collectors.pop_back();
    return placed;
}

// Nothing is built and mistakes are ignored, since the frame is skipped.
void DeckLoader::collectKeyframes(const json& items, std::vector<std::string>& names) const {
    std::vector<std::string> open;
    std::function<void(const json&)> visit = [&](const json& list) {
        if (!list.is_array())
            return;
        for (const auto& item : list) {
            if (item.is_object() && item.contains("keyframe") && item["keyframe"].is_string())
                names.push_back(item["keyframe"].get<std::string>());
            if (item.is_object() && item.contains("box"))
                visit(item["box"]);

            std::string group;
            if (item.is_string())
                group = item.get<std::string>();
            else if (item.is_object() && !findItemSpec(item))
                for (const auto& [key, val] : item.items())
                    if (deck_groups.count(key))
                        group = key;
            auto it = deck_groups.find(group);
            if (it == deck_groups.end() || std::find(open.begin(), open.end(), group) != open.end())
                continue;
            json args = it->second.params;
            if (item.is_object())
                for (const auto& [key, val] : item.items()) {
                    if (key == group && val.is_string())
                        args["id"] = val;
                    else if (args.contains(key) && !val.is_null())
                        args[key] = val;
                }
            open.push_back(group);
            visit(substituteArgs(it->second.items, args, group));
            open.pop_back();
        }
    };
    visit(items);
}

// A group is rebuilt at each use, as if its items were written there. The
// content cache hands back the same primitives, so a reuse moves them instead
// of cross-fading copies, and remove/set/keyframe inside it run every time.
std::set<PrimitivePtr> DeckLoader::expandGroup(SlideManager& show, const std::string& name,
                                               const json& call) {
    auto it = deck_groups.find(name);
    if (it == deck_groups.end())
        throw std::runtime_error("deck references unknown group \"" + name + "\", declare it "
                                                                             "as a top level list beside \"slides\"");
    const DeckGroup& g = it->second;
    if (std::find(expanding.begin(), expanding.end(), name) != expanding.end())
        throw std::runtime_error("group \"" + name + "\" uses itself");

    json args = g.params;
    std::string id;
    if (call.is_object()) {
        const json& value = call[name];
        if (value.is_string())
            id = value.get<std::string>();
        else if (!value.is_null())
            throw std::runtime_error("\"" + name + ": " + value.dump() + "\" : the value "
                                                                         "after a group name is its id, a name");
        for (const auto& [key, val] : call.items()) {
            if (key == name || key == "group")
                continue;
            if (key == "id")
                throw std::runtime_error("a group call takes its id after the name, write \"- " + name + ": some_id\" instead of \"id:\"");
            else if (!g.params.contains(key))
                deckWarn("ignored key \"{}\" on group \"{}\"", key, name);
            else if (!val.is_null()) // "key:" left empty keeps the default
                args[key] = val;
        }
    }
    for (const auto& [key, val] : args.items())
        if (val.is_null())
            throw std::runtime_error("group \"" + name + "\" needs \"" + key + ":\"");
    if (!id.empty()) {
        // it ends up in ids and label files through ${id}
        if (!isIdName(id))
            throw std::runtime_error("the id \"" + id + "\" of group \"" + name + "\" may only "
                                                                                  "hold letters, digits, _ and -");
        args["id"] = id;
    } else if (const std::string body = g.items.dump();
               body.find("\"$id\"") != std::string::npos || body.find("${id}") != std::string::npos)
        throw std::runtime_error("group \"" + name + "\" uses $id, give it one with \"- " + name + ": some_id\"");

    std::set<PrimitivePtr> placed;
    expanding.push_back(name);
    try {
        placed = collect([&] { buildFrame(show, substituteArgs(g.items, args, name)); });
    } catch (const std::exception& e) {
        expanding.pop_back();
        throw std::runtime_error(std::string(e.what()) + " (in group \"" + name + "\")");
    }
    expanding.pop_back();
    // tags, so "remove:" takes off every use of the group, or this one by its id
    for (const auto& ptr : placed) {
        show.addToGroup(name, ptr);
        if (!id.empty())
            show.addToGroup(id, ptr);
    }
    return placed;
}

void DeckLoader::buildFrame(SlideManager& show, const json& items) {
    for (const auto& item : items) {
        DeckLineScope line_scope(lineOf(item));
        if (item.is_string() && item == "step") {
            show << inNextFrame;
            // the next step inherits these items, re-placing one by its id moves it
            step_primitives.clear();
            continue;
        }
        if (item.is_string()) {
            std::string s = item.get<std::string>();
            if (deck_groups.count(s)) {
                if (named.count(s))
                    deckWarn("\"{}\" is both a group and an item id, \"- {}\" puts "
                             "the group here",
                             s, s);
                expandGroup(show, s, json());
                continue;
            }
            if (named.count(s)) {
                // no state was recorded for it, so replay wherever it was last placed
                auto prim = named[s];
                std::optional<StateInSlide> last;
                for (int i = show.getNumberSlides() - 1; i >= 0; --i) {
                    Slide& sl = show.getSlide(i);
                    auto it = sl.find(prim);
                    if (it != sl.end()) {
                        last = it->second;
                        break;
                    }
                }
                if (!last)
                    throw std::runtime_error("\"" + s + "\" has not been placed on any slide yet");
                show.addToLastSlide({prim, *last});
                markUsed(prim);
                continue;
            }
            throw std::runtime_error("deck references unknown group or item id \"" + s + "\"");
        }
        if (!item.is_object())
            throw std::runtime_error("deck items must be yaml maps, the bare \"- step\" marker, "
                                     "or the bare name of a top level group");
        if (item.contains("step"))
            throw std::runtime_error("\"step:\" subtrees were replaced by the flat "
                                     "\"- step\" marker : items after it belong to the next step");
        if (const std::string* called = groupCallOf(item)) {
            auto placed = expandGroup(show, *called, item);
            if (item.contains("group"))
                for (const auto& ptr : placed)
                    show.addToGroup(item["group"].get<std::string>(), ptr);
            continue;
        }
        if (item.contains("group")) {
            // every primitive the item adds, box subtree included, joins the group
            for (const auto& p : collect([&] { addItem(show, item); }))
                show.addToGroup(item["group"].get<std::string>(), p);
        } else {
            addItem(show, item);
        }
    }
}

// "uniforms:" and "textures:" on an "object:" item. A shader registered from
// C++ takes the same declarative inputs as a "shader:" item, with parameters
// named after the object rather than after the item's id.
//
// Its C++ owner binds uniforms of its own, so a reload drops only what the deck
// declared last time (in build()). retainTextures() is already that careful.
void DeckLoader::declareObjectShaderInputs(const ShaderPtr& shader, const std::string& object,
                                           const json& item) {
    if (!item.contains("uniforms") && !item.contains("textures"))
        return;
    // one shader however many slides show it, so two declarations would fight
    if (object_uniforms.count(object)) {
        deckWarn("object \"{}\" declares \"uniforms\" or \"textures\" on more than "
                 "one item ; only the first declaration is used",
                 object);
        return;
    }
    object_uniforms[object] = {shader, declareShaderUniforms(shader, item, object, false)};
    if (item.contains("textures"))
        declareShaderTextures(shader, item);
}

std::pair<ScreenPrimitivePtr, std::string> DeckLoader::makeScreenPrimitive(const json& item) {
    const ItemSpec* spec = findItemSpec(item);
    if (!spec || spec->kind != ItemSpec::Kind::Screen)
        throw std::runtime_error("expected a screen item (" + screenItemTypes() + "), got: " + item.dump());

    PrimitivePtr prim = cachedItem(item, spec->key(item), [&] { return spec->make(item); });
    std::string name = item.value("id", spec->name(item));
    if (spec->configure)
        spec->configure(prim, item, name);

    auto sp = std::static_pointer_cast<ScreenPrimitive>(prim);
    if (item.contains("depth"))
        sp->setDepth(item["depth"].get<int>());
    if (name != "")
        nameItem(name, sp, item.contains("id"));
    return {sp, name};
}

// children of a "stack" are laid out by the stack (below one another),
// so they are screen items without placement; "- step" works as usual, and
// "offset: [x, y]" shifts an item from wherever it is placed, so two items
// can share a label without overlapping
static void applyShift(StateInSlide& sis, const json& item) {
    if (!item.contains("offset"))
        return;
    sis.shift = readVec2(item["offset"], "offset");
}

// an item with an explicit "at" escapes the layout
void DeckLoader::buildStackChildren(SlideManager& show, const Stack2DPtr& stack,
                                    const json& items) {
    for (const auto& item : items) {
        DeckLineScope line_scope(lineOf(item));
        if (item.is_string() && item == "step") {
            show << inNextFrame;
            step_primitives.clear();
            continue;
        }
        if (item.is_string() || (item.is_object() && groupCallOf(item)))
            throw std::runtime_error("a stack cannot call a group, write its items in the stack");
        if (!item.is_object())
            throw std::runtime_error("stack items must be yaml maps (or the bare \"- step\" marker)");
        if (item.contains("step"))
            throw std::runtime_error("\"step:\" subtrees were replaced by the flat "
                                     "\"- step\" marker : items after it belong to the next step");
        if (item.contains("at")) { // explicit placement escapes the layout
            addItem(show, item);
            continue;
        }
        warnUnknownKeys(item);
        auto [prim, name] = makeScreenPrimitive(item);
        stack->addChild(prim);
        show.addToLastSlide(stack->place(prim, item.value("alpha", 1.)));
        markUsed(prim);
        if (item.contains("group"))
            show.addToGroup(item["group"].get<std::string>(), prim);
    }
}

// handle anchor of a stack item. "at" as [x,y] is a fixed handle, as a string
// a drag-editable label, falling back to the id
AnchorPtr DeckLoader::makeHandleAnchor(const json& item) {
    if (item.contains("at") && item["at"].is_array())
        return AbsoluteAnchor::Add(readVec2(item["at"], "at"));
    if (item.contains("at"))
        return LabelAnchor::Add(item["at"].get<std::string>());
    return LabelAnchor::Add(item.value("id", "stack"));
}

// the fields carried by the slide state rather than by the primitive, so a
// later "set" of any of them is animated by the transition
static void applyStateOptions(StateInSlide& sis, const json& item) {
    if (item.contains("alpha"))
        sis.alpha = item["alpha"].get<scalar>();
    if (item.contains("rot"))
        sis.angle = item["rot"].get<scalar>() * M_PI / 180.;
    if (item.contains("zoom"))
        sis.scale = item["zoom"].get<scalar>();
    if (item.contains("two_sided"))
        sis.plane.double_sided = item["two_sided"].get<bool>();
}

// "on: <id>" names a plane the T gizmo owns, a map is one the deck owns.
// In the map form each vector is [x,y,z] or a snippet name, so a plane can move
static ScreenPrimitiveInSlide placeOnPlane(ScreenPrimitivePtr prim, const json& on, scalar alpha) {
    if (on.is_boolean())
        throw std::runtime_error("\"on:\" read as a boolean. Quote plane ids like \"on\", "
                                 "\"off\", \"yes\" or \"no\"");
    if (on.is_string())
        return prim->onPlane(on.get<std::string>(), alpha);
    if (!on.is_object())
        throw std::runtime_error("\"on:\" must be a plane id, or {origin, u, normal}");
    for (const char* k : {"origin", "u", "normal"})
        if (!on.contains(k))
            throw std::runtime_error(std::string("\"on:\" as a map needs \"") + k + ":\"");

    LivePlane l;
    l.origin = readLiveVec(on["origin"], "on.origin");
    l.u = readLiveVec(on["u"], "on.u");
    l.normal = readLiveVec(on["normal"], "on.normal");
    // three constants make a plane that never moves, so resolve it once
    if (!l.origin.live() && !l.u.live() && !l.normal.live())
        return prim->onPlane(l.origin.fixed, l.u.fixed, l.normal.fixed, alpha);
    return prim->onPlane(l, alpha);
}

// applies the placement fields of a screen item, at (label, [x,y] or a named
// position), on (a world plane) or below/above/right_of/left_of
// "color", "fill_color", "thickness" and "filled" of a "set" blend into the new style
static void restyleShape(SlideManager& show, const std::string& name, const ScreenPrimitivePtr& prim,
                         const json& item) {
    StyleChange c;
    if (item.contains("color"))
        c.color = readColor(item["color"], glm::vec4(0.f, 0.f, 0.f, 1.f));
    if (item.contains("fill_color")) {
        c.fill_color = readColor(item["fill_color"], glm::vec4(0.f, 0.f, 0.f, 0.25f));
        c.filled = true;
    }
    if (item.contains("thickness"))
        c.thickness = item["thickness"].get<float>();
    if (item.contains("filled"))
        c.filled = item["filled"].get<bool>();
    if (!c.color && !c.fill_color && !c.thickness && !c.filled)
        return;
    if (auto a = std::dynamic_pointer_cast<Arrow2D>(prim))
        show << a->restyle(c);
    else if (auto b = std::dynamic_pointer_cast<Box2D>(prim))
        show << b->restyle(c);
    else if (auto sh = std::dynamic_pointer_cast<Shape2D>(prim))
        show << sh->restyle(c);
    else
        throw std::runtime_error("\"set: " + name + "\" changes \"color\", \"fill_color\", "
                                 "\"thickness\" or \"filled\" only on an arrow, a box or a shape");
}

// "reveal" and "focus" are slide state, so they are streamed for the frame
// being composed rather than set on the primitive
template <class Listing>
static void streamCues(SlideManager& show, const std::shared_ptr<Listing>& code,
                       const json& item) {
    if (item.contains("reveal")) {
        const json& r = item["reveal"];
        if (r.is_number_integer())
            show << code->reveal(r.get<int>());
        else if (r.is_string()) {
            const std::string v = r.get<std::string>();
            if (v == "START")
                show << code->reveal(START);
            else if (v == "END")
                show << code->reveal(END);
            else
                show << code->reveal(v);
        } else
            throw std::runtime_error("\"reveal\" takes START, END, a label or a line");
    }
    if (item.contains("focus")) {
        const json& f = item["focus"];
        if (f.is_string())
            show << code->focus(f.get<std::string>());
        else if (f.is_array() && f.size() == 2 && f[0].is_number_integer())
            show << code->focus(f[0].get<int>(), f[1].get<int>());
        else if (f.is_array() && f.size() == 2 && f[0].is_string())
            show << code->focus(f[0].get<std::string>(), f[1].get<std::string>());
        else if (f.is_null())
            show << code->unfocus();
        else
            throw std::runtime_error("\"focus\" takes a region, [label, label] or "
                                     "[first, last]");
    }
}

static void applyCodeCues(SlideManager& show, const ScreenPrimitivePtr& prim,
                          const json& item) {
    if (!item.contains("reveal") && !item.contains("focus"))
        return;
    if (auto code = std::dynamic_pointer_cast<Code>(prim))
        return streamCues(show, code, item);
    if (auto algo = std::dynamic_pointer_cast<Algorithm>(prim))
        return streamCues(show, algo, item);
    throw std::runtime_error("\"reveal\" and \"focus\" belong to a \"code\" or \"algo\" item");
}

// a "set" that moves an item keeps what it does not say
static void keepUnsaid(StateInSlide& sis, const std::optional<StateInSlide>& before, const json& item) {
    if (!before)
        return;
    if (!item.contains("alpha"))
        sis.alpha = before->alpha;
    sis.angle = before->angle;
    sis.scale = before->scale;
    sis.shift = before->shift;
}

void DeckLoader::placeScreenItem(SlideManager& show, ScreenPrimitivePtr prim,
                                 const json& item, const std::string& default_label,
                                 bool keep_placement, const StateInSlide* own) {
    scalar alpha = item.value("alpha", 1.);
    std::optional<StateInSlide> before;
    if (keep_placement) {
        auto& slide = show.getLastSlide();
        auto placed = slide.find(std::static_pointer_cast<Primitive>(prim));
        if (placed != slide.end())
            before = placed->second;
    }
    // recorded against the slide being composed, so it happens before any of
    // the placement branches return
    applyCodeCues(show, prim, item);

    // items sharing an "id:" are one primitive, which a slide can hold only once
    if (!keep_placement && !step_primitives.insert(prim).second)
        deckWarn("\"{}\" is placed twice on the same step. Both carry the same "
                 "\"id:\", so they are one primitive and the second placement moves the "
                 "first rather than adding a copy. Give them different ids, or drop the "
                 "ids to show both",
                 default_label.empty() ? item.dump() : default_label);

    if (item.contains("on"))
        for (const char* k : {"at", "follow", "below", "above", "right_of", "left_of"})
            if (item.contains(k))
                throw std::runtime_error(std::string("\"on:\" pastes an item onto a world "
                                                     "plane, which leaves no screen position to set with \"") +
                                         k + ":\"");

    struct {
        const char* key;
        placeX X;
        placeY Y;
    } relatives[] = {
        {"below", placeX::SAME_X, placeY::REL_BOTTOM},
        {"above", placeX::SAME_X, placeY::REL_TOP},
        {"right_of", placeX::REL_RIGHT, placeY::SAME_Y},
        {"left_of", placeX::REL_LEFT, placeY::SAME_Y},
    };
    for (const auto& rel : relatives) {
        if (!item.contains(rel.key))
            continue;
        scalar padding = item.value("padding", 0.01);
        ScreenPrimitivePtr other = nullptr; // null is relative to last inserted
        if (item[rel.key].is_string())
            other = resolveScreen(item[rel.key]);
        show << PlaceRelative(prim, other, rel.X, rel.Y, padding, padding);
        auto& slide = show.getLastSlide();
        auto placed = slide.find(std::static_pointer_cast<Primitive>(prim));
        if (placed != slide.end()) {
            keepUnsaid(placed->second, before, item);
            applyStateOptions(placed->second, item);
            applyShift(placed->second, item);
        }
        markUsed(prim);
        return;
    }

    ScreenPrimitiveInSlide pis;
    if (item.contains("on"))
        pis = placeOnPlane(prim, item["on"], alpha);
    else if (item.contains("follow")) {
        if (item.contains("at"))
            throw std::runtime_error("a \"follow:\" item has no \"at:\" (it rides a moving "
                                     "point) : use \"offset: [x, y]\" to shift it from that "
                                     "point");
        pis = prim->at(resolveFollow(item["follow"]));
        pis.second.alpha = alpha;
    } else if (item.contains("at") && item["at"].is_array())
        pis = prim->at(readVec2(item["at"], "at"), alpha);
    else if (item.contains("at")) {
        std::string at = item["at"];
        // sx, sy of -1 / 0 / +1 is flush-low / centre / flush-high on that axis
        auto edge = [&](int sx, int sy) {
            ScreenPrimitivePtr p = prim;
            pis = p->at([p, sx, sy] {
                vec2 m = Options::ScreenMargin;
                vec2 h = p->getRelativeSize() * 0.5;
                scalar x = sx < 0 ? m(0) + h(0) : (sx > 0 ? 1 - m(0) - h(0) : CENTER(0));
                scalar y = sy < 0 ? m(1) + h(1) : (sy > 0 ? 1 - m(1) - h(1) : CENTER(1));
                return vec2(x, y);
            });
            pis.second.alpha = alpha;
        };
        if (at == "TOP")
            pis = prim->at(TOP, alpha);
        else if (at == "CENTER")
            pis = prim->at(CENTER, alpha);
        else if (at == "BOTTOM")
            pis = prim->at(BOTTOM, alpha);
        else if (at == "TOP_LEFT")
            edge(-1, -1);
        else if (at == "TOP_RIGHT")
            edge(+1, -1);
        else if (at == "BOTTOM_LEFT")
            edge(-1, +1);
        else if (at == "BOTTOM_RIGHT")
            edge(+1, +1);
        else if (at == "LEFT")
            edge(-1, 0);
        else if (at == "RIGHT")
            edge(+1, 0);
        else
            pis = prim->at(at, alpha);
    } else if (own)
        pis = {prim, *own}; // the place the C++ gave, the deck only restyles it
    else if (default_label != "" && !prim->placesItself())
        pis = prim->at(default_label, alpha);
    else if (keep_placement) {
        // a "set" that only changes state keeps wherever the item already is
        auto& slide = show.getLastSlide();
        auto placed = slide.find(std::static_pointer_cast<Primitive>(prim));
        if (placed == slide.end())
            throw std::runtime_error("\"set\" of an item that is not on this slide");
        pis = {prim, placed->second};
    } else {
        // no placement given, center like `show << primitive`
        show << std::static_pointer_cast<Primitive>(prim);
        markUsed(prim);
        return;
    }
    keepUnsaid(pis.second, before, item);
    applyStateOptions(pis.second, item);
    applyShift(pis.second, item);
    if (own && item.contains("offset"))
        pis.second.shift += own->shift; // added to the C++ offset, never replacing it
    show.addToLastSlide(pis);
    // a "set" re-places an item it does not own, so no group or box claims it
    if (keep_placement)
        used_primitives.insert(pis.first);
    else
        markUsed(pis.first);
}

// mesh, surface and curve are built from the manifest alone, so one branch
// serves all three
static const ItemSpec* sceneSpecOf(const json& item) {
    const ItemSpec* spec = findItemSpec(item);
    return spec && spec->kind == ItemSpec::Kind::Scene ? spec : nullptr;
}

// "at:" is the gizmo label, "transform:" what snippets drive inside its frame
// "no_shadow" of a scene item. A set can write "no_shadow: false" to get the shadow back.
static void applyShadow(StateInSlide& sis, const json& item) {
    if (item.contains("no_shadow"))
        sis.shadow = readFlag(item, "no_shadow") ? 0 : 1;
}

static void refuseShadow(const std::string& name, const json& item) {
    if (item.contains("no_shadow"))
        throw std::runtime_error("\"" + name + "\" is not in the 3D scene, so it does not take \"no_shadow\"");
}

static PrimitiveInSlide placeSceneItem(const PolyscopePrimitivePtr& poly, const json& item) {
    scalar alpha = item.value("alpha", 1.);
    if (item.contains("at") && !item["at"].is_string())
        throw std::runtime_error("\"at:\" of a scene item names a transform label. A position "
                                 "goes in \"transform: {pos: [x, y, z]}\"");
    const std::string label = item.value("at", "");
    if (!item.contains("transform"))
        return label.empty() ? poly->at(alpha) : poly->at(label, alpha);
    const LiveTransform T = readTransform(item["transform"]);
    return label.empty() ? poly->at(T, alpha) : poly->at(label, T, alpha);
}

// The deck may give a C++ object a place only if the C++ left it none. What counts as
// The place of the object itself is a label, a transform, a plane, an offset, or an anchor other than the default.
static bool definesPlacement(const StateInSlide& s) {
    return s.persistentTransform.isActive() || s.liveTransform || s.hasPlane() || s.anchor != GlobalAnchor || s.offseted || s.shift != vec2::Zero() || s.LocalToWorld.getMatrix() != glm::mat4(1.f);
}

// the keys that give an item a place on the slide
static const char* deckPlacement(const json& item) {
    for (const char* k : {"at", "transform", "follow", "below", "above", "right_of", "left_of", "on"})
        if (item.contains(k))
            return k;
    return nullptr;
}

static void refuseOverride(const std::string& object, const StateInSlide& cpp, const json& item) {
    if (item.contains("in") && !cpp.viewports.empty())
        throw std::runtime_error("\"" + object + "\" is already placed in a viewport in C++, so the deck cannot give it \"in:\"");
    const char* key = deckPlacement(item);
    if (!key || !definesPlacement(cpp))
        return;
    std::string where = cpp.persistentTransform.isActive()
                            ? " at \"" + cpp.persistentTransform.getLabel() + "\""
                            : "";
    throw std::runtime_error("\"" + object + "\" already places itself in C++" + where + ", so the deck cannot give it \"" + key + ":\" : drop the key, "
                                                                                                                                   "or take the placement out of the C++");
}

// a 3D gizmo label, not a 2D position that only has a .pos file
static void requireGizmo(const std::string& object, const json& item) {
    if (!item.contains("at") || !item["at"].is_string())
        return;
    const std::string label = item["at"].get<std::string>();
    if (io::file_exists(Options::ProjectViewsPath + label + ".pos") && !io::file_exists(Options::ProjectViewsPath + label + ".transform"))
        throw std::runtime_error("\"" + object + "\" at \"" + label + "\" : it is a 2D label, "
                                                                      "and a scene item is placed at 3D gizmos");
}

// "at:", "transform:", "alpha:" and "in:" of a scene item, over the state it already has
static void placeScene(StateInSlide& sis, const json& item, const std::vector<ViewportPtr>& in) {
    if (item.contains("at") && !item["at"].is_string())
        throw std::runtime_error("\"at:\" of a scene item names a transform label. A position "
                                 "goes in \"transform: {pos: [x, y, z]}\"");
    if (item.contains("at"))
        sis.persistentTransform = PersistentTransform(item["at"].get<std::string>());
    if (item.contains("transform"))
        sis.liveTransform = readTransform(item["transform"]);
    if (item.contains("alpha"))
        sis.alpha = item["alpha"].get<scalar>();
    applyShadow(sis, item);
    if (!in.empty())
        sis.viewports = in;
}

// the state a C++ registration gave this primitive, null when it is not a registered object
static const StateInSlide* registeredState(const std::map<std::string, PrimitiveInSlide>& objects,
                                           const std::map<std::string, PrimitiveGroup>& groups,
                                           const PrimitivePtr& prim) {
    for (const auto& [n, pis] : objects)
        if (pis.first == prim)
            return &pis.second;
    for (const auto& [n, g] : groups) {
        auto it = g.buffer.find(prim);
        if (it != g.buffer.end())
            return &it->second;
    }
    return nullptr;
}

// Handles "at:" and "transform:" on a registered group, at its definition or in a "set".
// It is refused when a member already places itself, and otherwise given to the scene members that have no place.
static bool placeGroup(SlideManager& show, const std::string& name, const PrimitiveGroup& G,
                       const json& item, const std::vector<ViewportPtr>& in) {
    if (!deckPlacement(item) && !item.contains("no_shadow") && in.empty())
        return false;
    for (const auto& [ptr, sis] : G.buffer)
        refuseOverride(name, sis, item);
    for (const char* k : {"follow", "below", "above", "right_of", "left_of", "on"})
        if (item.contains(k))
            throw std::runtime_error("\"" + name + "\" is a group, placed at a gizmo label with "
                                                   "\"at:\" or with \"transform:\", not \"" +
                                     k + ":\"");
    requireGizmo(name, item);
    auto& slide = show.getLastSlide();
    bool any = false;
    for (const auto& [ptr, sis] : G.buffer) {
        if (!std::dynamic_pointer_cast<PolyscopePrimitive>(ptr)) {
            // a quantity or any other member goes along as registered
            if (!slide.contains(ptr))
                show.addToLastSlide(ptr, sis);
            continue;
        }
        auto now = slide.find(ptr);
        StateInSlide state = now != slide.end() ? now->second : sis;
        placeScene(state, item, in);
        show.addToLastSlide(ptr, state);
        any = true;
    }
    if (!any)
        throw std::runtime_error("\"" + name + "\" has no scene member the deck could place");
    return true;
}

void DeckLoader::addItem(SlideManager& show, const json& item) {
    warnUnknownKeys(item);
    if (item.contains("keyframe")) {
        show.markKeyframe(item["keyframe"].get<std::string>());
        return;
    }
    const std::vector<ViewportPtr> in = item.contains("in") ? viewports.readIn(item) : std::vector<ViewportPtr>();
    if (item.contains("remove")) {
        auto removeOne = [&](const std::string& name) {
            if (instantiated_groups.count(name)) {
                show.removeFromCurrentSlide(instantiated_groups[name]);
                return;
            }
            if (show.hasGroup(name)) {
                if (named.count(name))
                    deckWarn("\"{}\" is both a group and an item id, \"remove\" takes "
                             "off the group",
                             name);
                show.removeGroup(name);
                return;
            }
            show.removeFromCurrentSlide(resolve(name));
        };
        if (item["remove"].is_array())
            for (const auto& name : item["remove"])
                removeOne(name);
        else
            removeOne(item["remove"]);
    } else if (item.contains("set")) {
        // re-places or restyles an already defined item, without redefining it
        if (!item["set"].is_string())
            throw std::runtime_error("\"set\" takes the id of an item defined earlier");
        const std::string set_name = item["set"].get<std::string>();
        // For a group, the placement goes to its scene members that the C++ left without a place.
        if (!named.count(set_name) && instantiated_groups.count(set_name)) {
            if (!deckPlacement(item) && in.empty())
                throw std::runtime_error("\"set\" of the group \"" + set_name + "\" needs an \"at:\" label, a \"transform:\" or \"in:\"");
            for (const auto& [ptr, sis] : instantiated_groups[set_name].buffer)
                if (!show.getLastSlide().contains(ptr))
                    throw std::runtime_error("\"set\" of the group \"" + set_name + "\", which is not on this slide");
            placeGroup(show, set_name, instantiated_groups[set_name], item, in);
            for (const auto& [ptr, sis] : instantiated_groups[set_name].buffer)
                used_primitives.insert(ptr);
            return;
        }
        const PrimitivePtr target = resolve(set_name);
        if (const StateInSlide* cpp = registeredState(instantiated_objects, instantiated_groups, target))
            refuseOverride(set_name, *cpp, item);
        // a scene item is re-placed at another gizmo label, as "at:" does when it is defined
        if (auto poly = std::dynamic_pointer_cast<PolyscopePrimitive>(target)) {
            requireGizmo(set_name, item);
            auto& slide = show.getLastSlide();
            auto now = slide.find(std::static_pointer_cast<Primitive>(poly));
            if (now == slide.end())
                throw std::runtime_error("\"set\" of an item that is not on this slide");
            if (!item.contains("at") && !item.contains("transform") && !item.contains("no_shadow") && in.empty())
                throw std::runtime_error("\"set\" of a scene item needs an \"at:\" label, a "
                                         "\"transform:\", \"in:\" or \"no_shadow\"");
            // what the set does not say, alpha included, stays as it was
            StateInSlide state = now->second;
            placeScene(state, item, in);
            show.addToLastSlide(poly, state);
            used_primitives.insert(poly);
            return;
        }
        auto prim = resolveScreen(set_name);
        if (auto v = std::dynamic_pointer_cast<Viewport>(prim)) {
            ViewportItems::check(set_name, item);
            // the full scene is on every slide
            if (v->isMain() && !show.getLastSlide().contains(v))
                show << v;
            const auto now = show.getLastSlide().find(v);
            if (now == show.getLastSlide().end())
                throw std::runtime_error("\"set\" of the viewport \"" + set_name + "\", which is not on this slide");
            const StateInSlide before = now->second;
            placeScreenItem(show, v, item, "", true);
            ViewportItems::applyOptions(show, v, item, &before);
            return;
        }
        for (const char* k : {"in", "background", "resolution"})
            if (item.contains(k))
                throw std::runtime_error("\"" + set_name + "\" is a 2D item, so it does not take \"" + k + ":\"");
        refuseShadow(set_name, item);
        if (item.contains("depth"))
            prim->setDepth(item["depth"].get<int>());
        placeScreenItem(show, prim, item, "", true);
        restyleShape(show, set_name, prim, item);
    } else if (item.contains("replace")) {
        if (!item.contains("with"))
            throw std::runtime_error("\"replace\" item needs a \"with\" sub-item");
        std::string replaced = item["replace"];
        auto old = resolveScreen(replaced);
        // "with: id" uses an item defined earlier, and a map defines a new one.
        ScreenPrimitivePtr prim;
        if (item["with"].is_string()) {
            prim = resolveScreen(item["with"].get<std::string>());
            if (prim == old)
                throw std::runtime_error("\"replace: " + replaced + "\" is replaced by itself");
        } else
            prim = makeScreenPrimitive(item["with"]).first;
        show << Replace(prim, old);
        // the name now refers to the replacement, or a second "replace" would
        // resolve to the primitive just taken off the slide
        named[replaced] = prim;
        markUsed(prim);
    } else if (item.contains("object")) {
        std::string name = item["object"];
        if (group_registry.count(name) && !instantiated_groups.count(name))
            instantiated_groups[name] = group_registry[name]();
        if (instantiated_groups.count(name)) {
            if (item.contains("uniforms") || item.contains("textures") || item.contains("view"))
                throw std::runtime_error("\"object: " + name + "\" is a group of primitives, so "
                                                               "it has no \"uniforms\", \"textures\" or \"view\" of "
                                                               "its own : those belong to a single shader");
            const auto& G = instantiated_groups[name];
            if (!placeGroup(show, name, G, item, in))
                show << G;
            for (const auto& [ptr, sis] : G.buffer)
                markUsed(ptr);
            return;
        }
        if (!instantiated_objects.count(name)) {
            auto it = object_registry.find(name);
            if (it == object_registry.end())
                throw std::runtime_error("deck references unregistered object \"" + name + "\"");
            instantiated_objects[name] = it->second();
        }
        auto pis = instantiated_objects[name];
        // the C++ says where it goes, the deck may not say otherwise
        refuseOverride(name, pis.second, item);
        if (pis.first->isPolyscopePrimitive())
            requireGizmo(name, item);
        nameItem(item.value("id", name), pis.first, item.contains("id"));
        // a shader registered from C++ still takes its world space, its
        // uniforms and its textures from here
        auto sh = std::dynamic_pointer_cast<Shader>(pis.first);
        if (!sh && (item.contains("uniforms") || item.contains("textures") || item.contains("view")))
            throw std::runtime_error("\"object: " + name + "\" is not a shader, so it takes no "
                                                           "\"uniforms\", \"textures\" or \"view\"");
        if (sh) {
            declareShaderView(sh, item);
            declareObjectShaderInputs(sh, name, item);
        }
        if (!pis.first->isPolyscopePrimitive())
            refuseShadow(name, item);
        if (!pis.first->isPolyscopePrimitive() && !in.empty())
            throw std::runtime_error("\"" + name + "\" is not an object of the 3D scene, so it does not take \"in:\"");
        if (pis.first->isScreenSpace()) {
            const bool own = !deckPlacement(item) && definesPlacement(pis.second);
            placeScreenItem(show, std::static_pointer_cast<ScreenPrimitive>(pis.first), item, name,
                            false, own ? &pis.second : nullptr);
            return;
        }
        if (pis.first->isPolyscopePrimitive() && (item.contains("at") || item.contains("transform")))
            pis = placeSceneItem(std::static_pointer_cast<PolyscopePrimitive>(pis.first), item);
        applyShadow(pis.second, item);
        if (!in.empty())
            pis.second.viewports = in;
        show.addToLastSlide(pis);
        markUsed(pis.first);
    } else if (const ItemSpec* spec = sceneSpecOf(item)) {
        auto prim = cachedItem(item, spec->key(item), [&] { return spec->make(item); });
        std::string name = item.value("id", spec->name(item));
        if (spec->configure)
            spec->configure(prim, item, name);
        nameItem(name, prim, item.contains("id"));
        auto pis = placeSceneItem(std::static_pointer_cast<PolyscopePrimitive>(prim), item);
        applyShadow(pis.second, item);
        if (!in.empty())
            pis.second.viewports = in;
        show.addToLastSlide(pis);
        markUsed(prim);
    } else if (item.contains("arrow")) {
        const json& raw = item["arrow"];
        // "arrow: id" needs no from/to, registering "id/tail" and "id/tip" as params instead
        const bool shorthand = raw.is_string() || raw.is_null();
        const std::string id = raw.is_string()       ? raw.get<std::string>()
                               : item.contains("id") ? item.value("id", std::string())
                               : raw.is_object()     ? raw.value("id", std::string())
                                                     : std::string();
        const json& spec = shorthand ? item : raw;
        if (!shorthand) {
            if (!spec.is_object() || !spec.contains("from") || !spec.contains("to"))
                throw std::runtime_error("\"arrow\" item needs {from: ..., to: ...}, or just an id");
            for (const auto& [key, val] : spec.items())
                if (!arrowFields().count(key))
                    deckWarn("ignored key \"{}\" on an \"arrow\" item", key);
        }

        // an endpoint is [x,y] (a param when id'd), an item name (attached live), or a label
        auto endpoint = [&](const char* key, const char* suffix, const vec2& def) -> Arrow2D::Endpoint {
            json v = spec.contains(key) ? spec[key] : json{def(0), def(1)};
            ViewportPtr seen_by;
            // {follow: name} reads a live 2D or 3D point, and [x,y,z] is a fixed point of the scene.
            // {follow: {object: name, vertex: i}} is a vertex of a scene item.
            if (v.is_object()) {
                if (!v.contains("follow"))
                    throw std::runtime_error(std::string("arrow \"") + key + "\" : a map is {follow: <name>}");
                // {follow: [x,y,z]} is the same as the bare list
                if (v["follow"].is_array()) {
                    if (v.contains("in"))
                        seen_by = resolveViewport(v["in"]);
                    v = v["follow"];
                    if (seen_by && v.size() != 3)
                        throw std::runtime_error(std::string("arrow \"") + key + "\" : \"in\" goes with a 3D point [x, y, z], got " + v.dump());
                } else {
                    if (v.contains("in"))
                        throw std::runtime_error(std::string("arrow \"") + key + "\" : write the viewport in \"follow\", as in {follow: ear.tip} or {follow: {object: bunny, vertex: 12, in: ear}}");
                    Arrow2D::Endpoint e;
                    e.follow = resolveFollow(v["follow"]);
                    return e;
                }
            }
            if (v.is_array() && v.size() == 3) {
                Arrow2D::Endpoint e;
                std::function<vec()> point;
                if (id.empty())
                    point = [p = readVec3(v, "arrow endpoint")] { return p; };
                else
                    point = [param = Params::AddVec(id + "/" + suffix, readVec3(v, "arrow endpoint"))] { return vec(param); };
                if (seen_by)
                    e.follow = inViewport([point] { return std::optional<vec>(point()); }, seen_by, v.dump());
                else
                    e.follow = [point] { return WorldToScreen(point()); };
                return e;
            }
            if (v.is_array()) {
                Arrow2D::Endpoint e;
                vec2 p0 = readVec2(v, "arrow endpoint");
                if (id.empty()) {
                    e.fixed = p0;
                } else {
                    // the param is y-up like a shader uv, the arrow is y-down screen space
                    auto param = Params::AddVec2(id + "/" + suffix, vec2(p0(0), 1 - p0(1)));
                    e.follow = [param] { vec2 uv = param; return vec2(uv(0), 1 - uv(1)); };
                }
                return e;
            }
            std::string s = v;
            if (auto known = findNamed(s)) {
                auto sp = std::dynamic_pointer_cast<ScreenPrimitive>(known);
                if (!sp)
                    throw std::runtime_error("arrow endpoint \"" + s + "\" is not a screen primitive");
                return Arrow2D::Attach(sp);
            }
            // "follow:" reads a parameter, a snippet variable or a placer that was declared earlier.
            const auto snippets = Snippet::names();
            if (Params::components(s) > 0 || placer_registry.count(s) || std::find(snippets.begin(), snippets.end(), s) != snippets.end()) {
                Arrow2D::Endpoint e;
                e.follow = resolveFollow(s);
                return e;
            }
            // a name nothing declares is a new 2D point, named after the arrow's id when it has
            // one, unless a label of that name already has a .pos file
            if (!io::file_exists(Options::ProjectViewsPath + s + ".pos")) {
                Arrow2D::Endpoint e;
                auto param = Params::AddVec2(id.empty() ? s : id + "/" + s,
                                             vec2(def(0), 1 - def(1)));
                e.follow = [param] { vec2 uv = param; return vec2(uv(0), 1 - uv(1)); };
                return e;
            }
            return Arrow2D::AttachLabel(s);
        };

        auto prim = std::static_pointer_cast<Arrow2D>(
            cachedItem(item, "arrow:" + item.dump(), [&]() -> PrimitivePtr {
                return Arrow2D::Add(endpoint("from", "tail", vec2(0.4, 0.5)),
                                    endpoint("to", "tip", vec2(0.6, 0.5)));
            }));
        // endpoints may have been recreated, so re-resolve and restyle here
        prim->from = endpoint("from", "tail", vec2(0.4, 0.5));
        prim->to = endpoint("to", "tip", vec2(0.6, 0.5));
        auto offset = [&](const char* key) {
            return spec.contains(key) ? readVec2(spec[key], key) : vec2(0, 0);
        };
        prim->from.offset = offset("from_offset");
        prim->to.offset = offset("to_offset");
        prim->bend = spec.value("bend", 0.);
        // "head: false" (or 0) draws a plain line
        const json h = spec.value("head", json(0.015));
        prim->head = h.is_boolean() ? (h.get<bool>() ? 0.015 : 0.) : h.get<double>();
        prim->margin = spec.value("margin", 0.01);
        prim->style.thickness = spec.value("thickness", 3.);
        if (spec.contains("color"))
            prim->style.color = readColor(spec["color"], glm::vec4(0.f, 0.f, 0.f, 1.f));
        if (!id.empty())
            nameItem(id, prim, true);
        if (item.contains("depth"))
            prim->setDepth(item["depth"].get<int>());
        StateInSlide sis;
        sis.alpha = item.value("alpha", 1.);
        show.addToLastSlide({prim, sis});
        markUsed(prim);
    } else if (item.contains("box")) {
        if (!item["box"].is_array())
            throw std::runtime_error("\"box\" item needs a list of items to englobe");

        auto prim = std::static_pointer_cast<Box2D>(
            cachedItem(item, "box:" + item.dump(), [&]() -> PrimitivePtr { return Box2D::Add(); }));

        // inserted before its content, so it stays behind what it englobes
        StateInSlide sis;
        sis.alpha = item.value("alpha", 1.);
        show.addToLastSlide({prim, sis});
        markUsed(prim);

        // build the children as regular items, and englobe the screen
        // primitives they place, one shown on an earlier slide included
        const auto children = collect([&] { buildFrame(show, item["box"]); });

        // targets may have been recreated, so re-resolve and restyle here
        std::vector<ScreenPrimitivePtr> targets;
        for (const auto& p : children)
            if (auto sp = std::dynamic_pointer_cast<ScreenPrimitive>(p))
                targets.push_back(sp);
        prim->setTargets(targets);

        prim->setPadding(item.value("padding", 0.02));
        if (item.contains("padx"))
            prim->padding(0) = item["padx"].get<scalar>();
        if (item.contains("pady"))
            prim->padding(1) = item["pady"].get<scalar>();
        prim->pad_left = item.contains("pad_left")
                             ? std::optional<scalar>(item["pad_left"].get<scalar>())
                             : std::nullopt;
        prim->pad_right = item.contains("pad_right")
                              ? std::optional<scalar>(item["pad_right"].get<scalar>())
                              : std::nullopt;
        prim->pad_top = item.contains("pad_top")
                            ? std::optional<scalar>(item["pad_top"].get<scalar>())
                            : std::nullopt;
        prim->pad_bot = item.contains("pad_bot")
                            ? std::optional<scalar>(item["pad_bot"].get<scalar>())
                            : std::nullopt;
        prim->style.thickness = item.value("thickness", 3.);
        prim->style.filled = item.value("filled", false);
        if (item.contains("color"))
            prim->style.color = readColor(item["color"], glm::vec4(0.f, 0.f, 0.f, 1.f));
        if (item.contains("fill_color")) {
            prim->setFillColor(readColor(item["fill_color"], glm::vec4(0.f, 0.f, 0.f, 0.25f)));
            prim->style.filled = true;
        }

        if (item.contains("id"))
            nameItem(item["id"].get<std::string>(), prim, true);
    } else if (item.contains("stack")) {
        if (!item["stack"].is_array())
            throw std::runtime_error("\"stack\" item needs a list of items to lay out");

        auto prim = std::static_pointer_cast<Stack2D>(
            cachedItem(item, "stack:" + item.dump(), [&]() -> PrimitivePtr { return Stack2D::Add(); }));
        prim->handle = makeHandleAnchor(item);
        prim->spacing = item.value("spacing", 0.015);
        std::string align = item.value("align", "left");
        if (align == "left")
            prim->align = Stack2D::Align::LEFT;
        else if (align == "center")
            prim->align = Stack2D::Align::CENTER;
        else if (align == "right")
            prim->align = Stack2D::Align::RIGHT;
        else
            throw std::runtime_error("stack align must be left, center or right");

        prim->clearChildren();
        show.addToLastSlide({prim, StateInSlide(prim->handle)});
        markUsed(prim);
        if (item.contains("id"))
            nameItem(item["id"].get<std::string>(), prim, true);

        buildStackChildren(show, prim, item["stack"]);
    } else if (item.contains("viewport")) {
        const auto v = viewports.read(item);
        const std::string label = ViewportItems::defaultLabel(v);
        if (deckPlacement(item) || !label.empty())
            placeScreenItem(show, v, item, label);
        else {
            show << v;
            markUsed(v);
        }
        ViewportItems::applyOptions(show, v, item);
    } else if (item.contains("camera")) {
        std::string name = item["camera"];
        // a camera cuts unless asked to fly, fly: <seconds> sets the duration
        const auto& f = item.contains("fly") ? item["fly"] : json(false);
        bool fly = f.is_number() ? f.get<float>() > 0 : f.get<bool>();
        const std::string followed = item.contains("follow") ? item["follow"].dump() : "";
        std::string key = name + (fly ? ":fly" + f.dump() : "") + (followed.empty() ? "" : ":follow" + followed);
        if (!camera_cache.count(key)) {
            CameraEntry entry;
            // without a saved view, the camera with the name of the viewport frames its objects
            const bool own = in.size() == 1 && !in[0]->isMain() && in[0]->getName() == name;
            std::error_code ec;
            entry.cam = own && !std::filesystem::exists(formatCameraFilename(name), ec) ? CameraView::Frame(name, [](glm::vec3&, glm::vec3&) {})
                                                                                        : CameraView::Add(name, fly);
            if (f.is_number())
                entry.cam->setFlightDuration(f.get<float>());
            entry.file = formatCameraFilename(name);
            try {
                entry.last_modified = std::filesystem::last_write_time(entry.file);
            } catch (const std::exception&) {
            }
            camera_cache[key] = entry;
        }
        if (!followed.empty())
            camera_cache[key].cam->setFollow(followed, resolvePoint(item["follow"]));
        if (in.empty())
            show << camera_cache[key].cam;
        else
            show << In(in, camera_cache[key].cam);
    } else if (item.contains("background")) {
        const auto& b = item["background"];
        if (b.is_string() && !b.get<std::string>().starts_with('#'))
            show << Background(b.get<std::string>());
        else if (b.is_string() || b.is_array()) {
            const RGBA c = parseColor(b);
            show << Background(c.Value.x, c.Value.y, c.Value.z, c.Value.w);
        } else
            throw std::runtime_error("\"background\" takes a colour name, \"#rrggbb\" or [r,g,b(,a)]");
    } else if (item.contains("sun")) {
        show << sun_items.read(item);
    } else if (item.contains("pause")) {
        show << Pause::Add(item["pause"].get<TimeTypeSec>());
    } else {
        auto [prim, name] = makeScreenPrimitive(item);
        placeScreenItem(show, prim, item, name);
    }
}

} // namespace slope
