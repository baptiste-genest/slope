#include "slides/deck/items/ProjectNames.h"
#include "content/authoring/Params.h"
#include "content/authoring/Snippet.h"
#include "content/config/Options.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <regex>
#include <set>
#include <sstream>

namespace slope::ProjectNames {

namespace {

namespace fs = std::filesystem;

std::vector<std::string>& objects() {
    static std::vector<std::string> names;
    return names;
}

const std::map<std::string, std::set<std::string>>& extensions() {
    static const std::map<std::string, std::set<std::string>> e = {
        {"images", {".png", ".jpg", ".jpeg"}},
        {"gifs", {".gif"}},
        {"videos", {".mp4", ".mov", ".webm", ".mkv", ".avi"}},
        {"meshes", {".obj", ".ply", ".stl", ".off"}},
        {"clouds", {".ply", ".obj"}},
        {"shaders", {".frag", ".glsl", ".fs"}},
        {"code files", {".cpp", ".h", ".hpp", ".py", ".glsl", ".frag", ".lua", ".yaml"}},
        {"tex files", {".tex"}},
        {"csv files", {".csv"}},
    };
    return e;
}

// Files of a folder, relative to it. The disk is read at most every 2 seconds.
const std::vector<fs::path>& filesIn(const std::string& folder) {
    struct Listing {
        std::vector<fs::path> files;
        std::chrono::steady_clock::time_point at{};
    };
    static std::map<std::string, Listing> cache;
    Listing& l = cache[folder];
    const auto now = std::chrono::steady_clock::now();
    if (l.at.time_since_epoch().count() != 0 && now - l.at < std::chrono::seconds(2))
        return l.files;
    l.at = now;
    l.files.clear();
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator() && l.files.size() < 2000; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::error_code ignored;
        if (it->is_directory(ignored)) {
            if (it.depth() >= 2 || name.starts_with('.') || name == "slope_cache" || name == "build")
                it.disable_recursion_pending();
        } else if (!name.starts_with('.'))
            l.files.push_back(it->path().lexically_relative(folder));
    }
    return l.files;
}

std::set<std::string> filesWith(const std::string& folder, const std::set<std::string>& ext, bool stem) {
    std::set<std::string> out;
    for (fs::path p : filesIn(folder))
        if (ext.count(p.extension().string()))
            out.insert((stem ? p.replace_extension() : p).generic_string());
    return out;
}

// Values of "key: name" lines in the deck.
void valuesOf(const std::string& deck, const std::string& key, std::set<std::string>& out) {
    const std::regex re("^\\s*(?:- )?" + key + ":\\s+([A-Za-z_][\\w/.-]*)\\s*(?:#.*)?$");
    std::istringstream in(deck);
    std::string line;
    std::smatch m;
    while (std::getline(in, line))
        if (std::regex_match(line, m, re))
            out.insert(m[1]);
}

} // namespace

void setObjects(std::vector<std::string> names) { objects() = std::move(names); }

bool known(const std::string& kind) {
    static const std::set<std::string> k = {"items", "suns", "boards", "viewports", "labels", "transforms", "cameras",
                                            "objects", "params", "colors", "snippets"};
    return k.count(kind) || extensions().count(kind);
}

std::vector<std::string> list(const std::string& kind, const std::string& deck) {
    std::set<std::string> out;
    if (kind == "items") {
        valuesOf(deck, "id", out);
        valuesOf(deck, "object", out);
        valuesOf(deck, "load", out);
    } else if (kind == "suns") {
        valuesOf(deck, "sun", out);
        for (const char* off : {"none", "false", "true"})
            out.erase(off);
    } else if (kind == "boards")
        valuesOf(deck, "board", out);
    else if (kind == "viewports") {
        valuesOf(deck, "viewport", out);
        valuesOf(deck, "in", out);
        out.insert("main");
    }
    else if (kind == "labels")
        out = filesWith(Options::ProjectViewsPath, {".pos"}, true);
    else if (kind == "transforms")
        out = filesWith(Options::ProjectViewsPath, {".transform"}, true);
    else if (kind == "cameras") {
        out = filesWith(Options::ProjectViewsPath, {".json"}, true);
        out.erase("params");
        out.erase("timings");
    } else if (kind == "objects")
        out.insert(objects().begin(), objects().end());
    else if (kind == "params" || kind == "colors") {
        for (const auto& n : Params::names())
            if (kind == "params" || Params::components(n) == 4)
                out.insert(n);
    } else if (kind == "snippets") {
        const auto names = Snippet::names();
        out.insert(names.begin(), names.end());
    } else if (auto e = extensions().find(kind); e != extensions().end())
        out = filesWith(Options::ProjectDataPath, e->second, false);
    return {out.begin(), out.end()};
}

} // namespace slope::ProjectNames
