#include "slides/ui/DocTexts.h"
#include "content/config/Options.h"
#include "slides/deck/items/DeckItem.h"

#include "yaml-cpp/yaml.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <sstream>

namespace slope {

namespace {

namespace fs = std::filesystem;

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \n"), b = s.find_last_not_of(" \n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::vector<std::string> parts(const std::string& row) {
    std::vector<std::string> out;
    std::istringstream in(row);
    std::string part;
    while (std::getline(in, part, '|'))
        out.push_back(trimmed(part));
    out.resize(4);
    return out;
}

DocTexts::Key readKey(const std::string& name, const std::string& row) {
    const auto p = parts(row);
    return {name, p[0], p[1], p[2], p[3]};
}

std::vector<DocTexts::Key> readKeys(const YAML::Node& map) {
    std::vector<DocTexts::Key> out;
    for (const auto& kv : map)
        out.push_back(readKey(kv.first.as<std::string>(), kv.second.as<std::string>()));
    return out;
}

std::string text(const YAML::Node& map, const char* key) {
    return map[key] ? trimmed(map[key].as<std::string>()) : "";
}

DocTexts::Page readPage(const fs::path& file) {
    DocTexts::Page page;
    const YAML::Node root = YAML::LoadFile(file.string());
    page.example = text(root, "example");
    for (const auto& kv : root) {
        if (!kv.second.IsMap())
            continue;
        DocTexts::Section s{kv.first.as<std::string>(), {}, text(kv.second, "about"), text(kv.second, "example")};
        for (const auto& row : kv.second)
            if (const auto name = row.first.as<std::string>(); name != "about" && name != "example")
                s.rows.emplace_back(name, row.second.as<std::string>());
        page.sections.push_back(std::move(s));
    }
    return page;
}

DocTexts read(const std::vector<fs::path>& files) {
    DocTexts d;
    for (const auto& f : files)
        try {
            const std::string name = f.stem().string();
            if (f.parent_path().filename() != "deck") {
                if (name == "shader") d.shader = readPage(f);
                if (name == "snippet") d.snippet = readPage(f);
                if (name == "stdlib") d.stdlib = readPage(f);
                if (name == "python") d.python = readPage(f);
                if (name == "cpp") d.cpp = readPage(f);
                continue;
            }
            const YAML::Node root = YAML::LoadFile(f.string());
            if (name == "shared") {
                d.screen = readKeys(root["screen"]);
                d.scene = readKeys(root["scene"]);
            } else if (name == "structure") {
                d.file = readKeys(root["file"]);
                d.frame = readKeys(root["frame"]);
                d.marks = readKeys(root["marks"]);
                d.config = readKeys(root["config"]);
                d.example = text(root, "example");
            } else
                for (const auto& kv : root) {
                    const auto type = kv.first.as<std::string>();
                    const auto value = parts(text(kv.second, "value"));
                    DocTexts::Item item{{type, value[0], "", "", value[1]}, text(kv.second, "does"), text(kv.second, "example"), {}};
                    if (kv.second["keys"])
                        item.keys = readKeys(kv.second["keys"]);
                    d.items[type] = std::move(item);
                }
        } catch (const std::exception& e) {
            d.error += (d.error.empty() ? "" : "\n") + f.filename().string() + ": " + e.what();
        }
    return d;
}

} // namespace

std::string DocTexts::Key::start(const std::string& item) const {
    // the deck creates this param, and the author edits it in the Tuner
    if (takes == "color or param")
        return "palette/" + item + (name == "color" ? "" : "_" + name);
    // the default color is a word that the deck cannot read
    if (takes == "color")
        return "\"#d9534f\"";
    return by_default;
}

const std::string& DocTexts::Page::of(const std::string& section, const std::string& name) const {
    static const std::string none;
    for (const auto& s : sections)
        if (s.title == section)
            for (const auto& [n, t] : s.rows)
                if (n == name)
                    return t;
    return none;
}

const DocTexts& DocTexts::get() {
    static DocTexts texts;
    static std::map<fs::path, fs::file_time_type> read_at;
    static std::chrono::steady_clock::time_point checked{};
    const auto now = std::chrono::steady_clock::now();
    if (checked.time_since_epoch().count() != 0 && now - checked < std::chrono::seconds(1))
        return texts;
    checked = now;

    std::map<fs::path, fs::file_time_type> found;
    std::error_code ec;
    for (const fs::path& folder : {fs::path(Options::DocPath), fs::path(Options::DocPath) / "deck"})
        for (const auto& e : fs::directory_iterator(folder, ec))
            if (e.path().extension() == ".yaml")
                found[e.path()] = fs::last_write_time(e.path(), ec);
    if (found == read_at && !found.empty())
        return texts;
    read_at = found;
    std::vector<fs::path> files;
    for (const auto& [f, t] : found)
        files.push_back(f);
    texts = read(files);
    if (files.empty())
        texts.error = "No text found in " + Options::DocPath;
    return texts;
}

const DocTexts::Key* DocTexts::find(const ItemSpec& spec, const std::string& key) const {
    auto in = [&](const std::vector<Key>& keys) -> const Key* {
        const auto it = std::find_if(keys.begin(), keys.end(), [&](const Key& k) { return k.name == key; });
        return it == keys.end() ? nullptr : &*it;
    };
    if (auto it = items.find(spec.type); it != items.end())
        if (const Key* k = in(it->second.keys))
            return k;
    const bool scene_first = spec.kind == ItemSpec::Kind::Scene;
    if (const Key* k = in(scene_first ? scene : screen))
        return k;
    return in(scene_first ? screen : scene);
}

std::vector<const DocTexts::Key*> DocTexts::keysOf(const ItemSpec& spec) const {
    std::vector<const Key*> out;
    auto accepted = [&](const std::string& k) {
        return spec.fields.count(k) || (spec.type == "arrow" && arrowFields().count(k));
    };
    auto add = [&](const std::vector<Key>& keys) {
        for (const Key& k : keys)
            if (accepted(k.name) && std::none_of(out.begin(), out.end(), [&](const Key* o) { return o->name == k.name; }))
                out.push_back(&k);
    };
    if (auto it = items.find(spec.type); it != items.end())
        add(it->second.keys);
    const bool scene_first = spec.kind == ItemSpec::Kind::Scene;
    add(scene_first ? scene : screen);
    add(scene_first ? screen : scene);
    return out;
}

} // namespace slope
