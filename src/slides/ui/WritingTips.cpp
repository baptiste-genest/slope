#include "slides/ui/WritingTips.h"
#include "slides/ui/DocTexts.h"
#include "slides/ui/EditorTheme.h"

#include "content/screen_primitives/gpu/Shader.h"
#include "content/authoring/Snippet.h"
#include "slides/deck/items/DeckItem.h"
#include "slides/deck/items/ProjectNames.h"
#include "content/config/Options.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace slope {

namespace {

using DeckText::Edit;

enum class Kind { None,
                  Deck,
                  Shader,
                  Snippet,
                  Python };

// How much the lists show.
enum class Level { Words,
                   Texts,
                   Examples };

// they change with the palette
const ImVec4& kKey = theme::Cyan;        // keys and signatures
const ImVec4& kValue = theme::Orange;    // what a key takes
const ImVec4& kUsed = theme::Green;      // keys that the item already has
const ImVec4& kComment = theme::Comment; // default values and comments
const ImVec4& kWrong = theme::Red;

std::string lowerExt(const std::filesystem::path& p) {
    std::string e = p.extension().string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return e;
}

bool listed(const std::vector<std::filesystem::path>& v, const std::filesystem::path& p) {
    return std::find(v.begin(), v.end(), p) != v.end();
}

Kind classify(const std::filesystem::path& file) {
    const std::string e = lowerExt(file);
    if (e == ".yaml" || e == ".yml")
        return Kind::Deck;
    if (e == ".frag" || e == ".glsl" || e == ".fs" || listed(Shader::WatchedFiles(), file))
        return Kind::Shader;
    if (e == ".lua" || listed(Snippet::WatchedFiles(), file))
        return Kind::Snippet;
    if (e == ".py")
        return Kind::Python;
    return Kind::None;
}

// the watcher lists touch the disk, so a file is classified once
Kind kindOf(const std::filesystem::path& file) {
    static std::filesystem::path last;
    static Kind kind = Kind::None;
    if (file != last) {
        last = file;
        kind = classify(file);
    }
    return kind;
}

ImGuiTextFilter& filter() {
    static ImGuiTextFilter f;
    return f;
}

bool filtering() { return filter().IsActive(); }

// True when a text passes the filter, or when there is no filter.
bool matches(std::initializer_list<std::string> texts) {
    return !filtering() || std::any_of(texts.begin(), texts.end(), [](const std::string& t) { return filter().PassFilter(t.c_str()); });
}

// Choices of the top bar, saved in the cache of the project.
struct Settings {
    Level level = Level::Texts;
    // Shows the item under the cursor of the editor.
    bool follow = true;

    static std::filesystem::path file() { return std::filesystem::path(Options::CachePath) / "documentation_level"; }
    void save() const { std::ofstream(file()) << int(level) << " " << follow; }
};

Settings& settings() {
    static Settings s = [] {
        Settings read;
        std::ifstream in(Settings::file());
        int n;
        bool follow;
        if (in >> n)
            read.level = Level(std::clamp(n, 0, 2));
        if (in >> follow)
            read.follow = follow;
        return read;
    }();
    return s;
}

Level level() { return settings().level; }

void topBar(bool deck) {
    const std::pair<Level, const char*> levels[] = {{Level::Words, "words"}, {Level::Texts, "texts"}, {Level::Examples, "examples"}};
    // three tabs, with a line under the selected one
    for (const auto& [l, name] : levels) {
        const bool on = level() == l;
        const ImVec2 size = ImGui::CalcTextSize(name);
        ImGui::PushID(name);
        if (ImGui::InvisibleButton("tab", ImVec2(size.x, ImGui::GetFrameHeight()))) {
            settings().level = l;
            settings().save();
        }
        ImGui::PopID();
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddText(ImVec2(a.x, a.y + ImGui::GetStyle().FramePadding.y), ImGui::ColorConvertFloat4ToU32(on || hovered ? theme::Text : theme::Muted), name);
        if (on)
            draw->AddRectFilled(ImVec2(a.x, b.y - 2), b, ImGui::ColorConvertFloat4ToU32(theme::Purple));
        ImGui::SameLine(0, 14);
    }
    if (deck) {
        const char* name = "follow cursor";
        const float width = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(name).x;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - width));
        if (ImGui::Checkbox(name, &settings().follow))
            settings().save();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Shows the item under the cursor of the editor.");
    } else
        ImGui::NewLine();
    ImGuiTextFilter& f = filter();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##tips-filter", "search", f.InputBuf, IM_ARRAYSIZE(f.InputBuf)))
        f.Build();
}

// Font of the code, for the rows of the panel.
struct Mono {
    ImFont* font;
    float px;
};

void wrapped(const ImVec4& color, const std::string& text) {
    if (text.empty())
        return;
    ImGui::PushTextWrapPos(0.f);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

// Text on the same line when it fits, on the next line otherwise.
void beside(const ImVec4& color, const std::string& text) {
    if (text.empty())
        return;
    ImGui::SameLine();
    if (ImGui::CalcTextSize(text.c_str()).x > ImGui::GetContentRegionAvail().x)
        ImGui::NewLine();
    wrapped(color, text);
}

bool clicked(const char* what) {
    if (!ImGui::IsItemHovered())
        return false;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::SetTooltip("%s", what);
    return ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

// Code of an example. A long line continues with its indentation, and comments are in gray.
void codeBlock(const std::string& code, Mono mono) {
    ImGui::PushFont(mono.font, mono.px);
    ImGui::PushTextWrapPos(0.f);
    const float space = ImGui::CalcTextSize(" ").x;
    const float left = ImGui::GetCursorPosX();
    std::istringstream lines(code);
    for (std::string line; std::getline(lines, line);) {
        const size_t begin = line.find_first_not_of(' ');
        if (begin == std::string::npos) {
            ImGui::NewLine();
            continue;
        }
        size_t comment = std::string::npos;
        for (const char* mark : {"# ", "// ", "-- "}) {
            const size_t at = line.find(mark);
            if (at != std::string::npos && (at == begin || line[at - 1] == ' '))
                comment = std::min(comment, at);
        }
        const std::string text = line.substr(begin, comment == std::string::npos ? comment : comment - begin);
        ImGui::SetCursorPosX(left + begin * space);
        if (!text.empty())
            ImGui::TextUnformatted(text.c_str());
        if (comment == std::string::npos)
            continue;
        const std::string note = line.substr(comment);
        if (!text.empty()) {
            // the comment goes below its line when there is no room for it
            ImGui::SameLine(0, 0);
            if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(note.c_str()).x) {
                ImGui::NewLine();
                ImGui::SetCursorPosX(left + (begin + 2) * space);
            }
        }
        ImGui::PushStyleColor(ImGuiCol_Text, kComment);
        ImGui::TextUnformatted(note.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
}

// A signature, and below it what it does.
void signatureRow(const std::string& signature, const std::string& does, Mono mono) {
    if (!matches({signature, does}))
        return;
    ImGui::PushFont(mono.font, mono.px);
    wrapped(kKey, signature);
    ImGui::PopFont();
    // a search also shows the texts, because it can match them
    if (level() == Level::Words && !filtering())
        return;
    ImGui::Indent();
    wrapped(theme::Muted, does);
    ImGui::Unindent();
}

// Name of a key, with what it takes, its default value and what it does. Returns true on a click on the name.
bool keyRow(const DocTexts::Key& k, Mono mono, const ImVec4& color, const char* on_click = nullptr) {
    ImGui::PushFont(mono.font, mono.px);
    const bool flag = k.takes.empty();
    ImGui::TextColored(color, "%s%s", k.name.c_str(), flag ? "" : ":");
    const bool pressed = on_click && clicked(on_click);
    beside(kValue, k.takes);
    if (!k.by_default.empty())
        beside(kComment, "= " + k.by_default);
    ImGui::PopFont();
    ImGui::Indent();
    wrapped(theme::Muted, k.does);
    ImGui::Unindent();
    return pressed;
}

bool section(const char* title, bool open) {
    if (filtering())
        ImGui::SetNextItemOpen(true);
    return ImGui::CollapsingHeader(title, open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
}

void keyList(const std::vector<DocTexts::Key>& keys, Mono mono) {
    if (level() == Level::Words && !filtering()) {
        std::string words;
        for (const auto& k : keys)
            words += (words.empty() ? "" : "  ") + k.name;
        ImGui::PushFont(mono.font, mono.px);
        wrapped(kKey, words);
        ImGui::PopFont();
        return;
    }
    for (const auto& k : keys)
        if (matches({k.name, k.takes, k.does}))
            keyRow(k, mono, kKey);
}

// Lists of names are computed again when the deck changes, and every second for the files.
const std::vector<std::string>& namesOf(const std::string& kind, const std::string& deck) {
    struct Entry {
        size_t deck = 0;
        double at = -1;
        std::vector<std::string> names;
    };
    static std::map<std::string, Entry> cache;
    Entry& e = cache[kind];
    const size_t hash = std::hash<std::string>{}(deck);
    if (e.at < 0 || e.deck != hash || ImGui::GetTime() - e.at > 1)
        e = {hash, ImGui::GetTime(), ProjectNames::list(kind, deck)};
    return e.names;
}

// Names of the project that fit a key. Returns the one that is clicked.
std::string nameList(const std::string& kind, const std::string& deck, const std::string& written, Mono mono) {
    // shows the names that start like the written one, or all of them when it is complete
    const auto& all = namesOf(kind, deck);
    std::vector<std::string> names;
    if (std::find(all.begin(), all.end(), written) == all.end())
        for (const auto& n : all)
            if (n.find(written) != std::string::npos)
                names.push_back(n);
    if (names.empty())
        names = all;
    if (names.empty())
        return "";
    std::string chosen;
    ImGui::Indent();
    wrapped(kComment, "In this project (" + kind + "):");
    ImGui::PushFont(mono.font, mono.px);
    const size_t most = 40;
    const float space = ImGui::CalcTextSize("  ").x;
    for (size_t i = 0; i < std::min(names.size(), most); i++) {
        if (i > 0) {
            ImGui::SameLine(0, space);
            if (ImGui::CalcTextSize(names[i].c_str()).x > ImGui::GetContentRegionAvail().x)
                ImGui::NewLine();
        }
        ImGui::TextColored(names[i] == written ? kUsed : theme::Text, "%s", names[i].c_str());
        if (clicked("write this name"))
            chosen = names[i];
    }
    ImGui::PopFont();
    if (names.size() > most)
        wrapped(kComment, "and " + std::to_string(names.size() - most) + " more. Write the first letters.");
    ImGui::Unindent();
    return chosen;
}

const ItemSpec* specOf(const std::string& type) {
    for (const auto& spec : itemSpecs())
        if (spec.type == type)
            return &spec;
    return nullptr;
}

// An example, with a button that writes it in the deck.
std::optional<Edit> exampleBlock(const std::string& example, const std::string& text, size_t cursor, Mono mono) {
    if (example.empty())
        return std::nullopt;
    codeBlock(example, mono);
    ImGui::PushID(example.c_str());
    const bool add = ImGui::SmallButton("add to the deck");
    ImGui::PopID();
    if (add)
        return DeckText::addItem(text, cursor, example);
    return std::nullopt;
}

// Code that makes an animated object, with a button that copies it.
void objectCode(const DocTexts& docs, Mono mono) {
    for (const auto& [title, page] : {std::pair{"Animate an object in C++", &docs.cpp}, std::pair{"Animate an object in Python", &docs.python}}) {
        if (!ImGui::CollapsingHeader(title))
            continue;
        codeBlock(page->example, mono);
        ImGui::PushID(title);
        if (ImGui::SmallButton("copy"))
            ImGui::SetClipboardText(page->example.c_str());
        ImGui::PopID();
    }
}

// Error of an item whose type is not known.
void unknownItem(const DeckText::Item& item, const std::string& text, const DocTexts& docs) {
    const DeckText::Key& first = item.keys[0];
    std::vector<std::string> names = {"step", "bonus"};
    for (const auto& spec : itemSpecs())
        names.push_back(spec.type);
    for (const auto* list : {&docs.file, &docs.frame})
        for (const auto& k : *list)
            names.push_back(k.name);
    names.push_back("background");
    // groups are written at the start of a line
    static const std::regex group(R"((?:^|\n)([A-Za-z_]\w*):)");
    for (std::sregex_iterator it(text.begin(), text.end(), group), end; it != end; ++it)
        names.push_back((*it)[1]);
    for (const auto& id : namesOf("items", text))
        names.push_back(id);
    if (std::find(names.begin(), names.end(), first.name) != names.end())
        return;
    const std::string near = DeckText::closest(first.name, names);
    wrapped(kWrong, "\"" + first.name + "\" is not an item." + (near.empty() ? "" : " Did you mean \"" + near + "\"?"));
    ImGui::Separator();
}

// Everything about the item under the cursor. A click writes in the deck.
std::optional<Edit> itemCard(const DeckText::Item& item, const std::string& text, size_t cursor, const DocTexts& docs, Mono mono) {
    const ItemSpec* spec = specOf(item.type);
    const auto doc = docs.items.find(item.type);
    if (!spec || doc == docs.items.end())
        return std::nullopt;
    const DocTexts::Item& d = doc->second;
    std::optional<Edit> edit;
    auto written = [&](const std::string& key) {
        const DeckText::Key* k = item.find(key);
        return k ? text.substr(k->value_begin, k->value_end - k->value_begin) : std::string();
    };
    auto names = [&](const DocTexts::Key& k) {
        if (k.names.empty() || item.at_cursor != k.name)
            return;
        if (const auto n = nameList(k.names, text, written(k.name), mono); !n.empty())
            edit = DeckText::setValue(text, item, k.name, n);
    };

    // scrolls to the top for another item, or to the key when it is not visible
    static std::string last_item, last_key;
    const std::string this_item = item.type + std::to_string(item.begin);
    const bool key_changed = this_item != last_item || item.at_cursor != last_key;
    if (this_item != last_item)
        ImGui::SetScrollY(0);
    last_item = this_item;
    last_key = item.at_cursor;

    ImGui::PushFont(mono.font, mono.px * 1.2f);
    ImGui::TextColored(kUsed, "%s:", item.type.c_str());
    beside(kValue, d.value.takes);
    ImGui::PopFont();
    wrapped(theme::Text, d.does);
    names(d.value);
    if (item.type == "object")
        objectCode(docs, mono);

    for (const auto* list : {&item.keys, &item.inner})
        for (const auto& k : *list) {
            if (k.name == item.type || spec->fields.count(k.name) || (item.type == "arrow" && arrowFields().count(k.name)))
                continue;
            std::vector<std::string> all;
            for (const auto* known : docs.keysOf(*spec))
                all.push_back(known->name);
            const std::string near = DeckText::closest(k.name, all);
            wrapped(kWrong, "\"" + k.name + "\" is not a key of " + item.type + "." + (near.empty() ? "" : " Did you mean \"" + near + "\"?"));
            if (!near.empty() && clicked("correct it"))
                edit = Edit{k.begin, k.begin + k.name.size(), near};
        }
    ImGui::Spacing();

    for (const auto* k : docs.keysOf(*spec)) {
        const bool here = item.at_cursor == k->name;
        const bool used = item.find(k->name) != nullptr;
        ImGui::BeginGroup();
        const ImVec2 top = ImGui::GetCursorScreenPos();
        ImGui::PushID(k->name.c_str());
        if (keyRow(*k, mono, used ? kUsed : kKey, used ? "go to this key" : "add this key"))
            edit = DeckText::addKey(text, item, k->name, k->takes.empty() ? std::nullopt : std::optional(k->start(item.type)));
        names(*k);
        ImGui::PopID();
        ImGui::EndGroup();
        if (here)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(top.x - 8, top.y), ImVec2(top.x - 5, ImGui::GetItemRectMax().y),
                                                      ImGui::ColorConvertFloat4ToU32(kUsed));
        if (here && key_changed && ImGui::GetItemRectMax().y > ImGui::GetWindowPos().y + ImGui::GetWindowHeight())
            ImGui::SetScrollHereY(0.5f);
    }
    if (!d.example.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(kComment, "example");
        if (auto e = exampleBlock(d.example, text, cursor, mono))
            edit = e;
    }
    ImGui::Separator();
    return edit;
}

std::optional<Edit> itemRow(const ItemSpec& spec, const std::string& text, size_t cursor, const DocTexts& docs, Mono mono) {
    static const DocTexts::Item none;
    const auto found = docs.items.find(spec.type);
    const DocTexts::Item& d = found == docs.items.end() ? none : found->second;
    // keys of every item are in their own section
    std::vector<const DocTexts::Key*> keys;
    std::string words;
    for (const auto* k : docs.keysOf(spec)) {
        const bool own = std::any_of(d.keys.begin(), d.keys.end(), [&](const auto& o) { return &o == k; });
        if (!own && spec.kind != ItemSpec::Kind::Custom)
            continue;
        words += (words.empty() ? "" : "  ") + k->name;
        if (own)
            keys.push_back(k);
    }
    const bool match = matches({spec.type, d.does, d.value.takes});
    auto passes = [&](const DocTexts::Key* k) { return match || matches({k->name, k->does}); };
    if (!match && std::none_of(keys.begin(), keys.end(), passes))
        return std::nullopt;

    std::optional<Edit> edit;
    ImGui::PushFont(mono.font, mono.px);
    ImGui::TextColored(kKey, "%s:", spec.type.c_str());
    if (!d.example.empty() && clicked("add to the deck"))
        edit = DeckText::addItem(text, cursor, d.example);
    beside(kValue, d.value.takes);
    ImGui::PopFont();
    ImGui::Indent();
    if (level() == Level::Words && !filtering())
        wrapped(theme::Muted, words);
    else {
        wrapped(theme::Text, d.does);
        for (const auto* k : keys)
            if (passes(k))
                keyRow(*k, mono, kKey);
    }
    if (level() == Level::Examples) {
        if (auto e = exampleBlock(d.example, text, cursor, mono))
            edit = e;
        if (spec.type == "object")
            objectCode(docs, mono);
    }
    ImGui::Unindent();
    ImGui::Spacing();
    return edit;
}

std::optional<Edit> deckTips(const std::string& text, size_t cursor, const DocTexts& docs, Mono mono) {
    std::optional<Edit> edit;
    if (!filtering() && settings().follow)
        if (const auto item = DeckText::itemAt(text, cursor)) {
            if (item->type.empty())
                unknownItem(*item, text, docs);
            else
                edit = itemCard(*item, text, cursor, docs, mono);
        }

    const std::pair<ItemSpec::Kind, const char*> families[] = {
        {ItemSpec::Kind::Screen, "On the screen"},
        {ItemSpec::Kind::Scene, "In the 3D scene"},
        {ItemSpec::Kind::Custom, "Slide"},
    };
    for (const auto& [kind, title] : families)
        if (section(title, true))
            for (const auto& spec : itemSpecs())
                if (spec.kind == kind)
                    if (auto e = itemRow(spec, text, cursor, docs, mono))
                        edit = e;
    if (section("Keys of every item on the screen", false))
        keyList(docs.screen, mono);
    if (section("Keys of every object of the 3D scene", false))
        keyList(docs.scene, mono);
    if (section("The deck file", false)) {
        if (!filtering() && level() != Level::Words)
            codeBlock(docs.example, mono);
        for (const auto* keys : {&docs.file, &docs.frame, &docs.marks})
            keyList(*keys, mono);
    }
    if (section("config", false))
        keyList(docs.config, mono);
    return edit;
}

// Functions of src/shaders. Their signatures are read from the files, so a new function appears without a text.

struct StdlibEntry {
    std::string name, signature;
};
struct StdlibFile {
    std::string file;
    std::vector<StdlibEntry> entries;
};

// superseded headers, kept for old shaders but not offered
bool stdlibHidden(const std::string& file) { return file == "plot2d.glsl"; }

const std::vector<StdlibFile>& stdlib() {
    static const std::vector<StdlibFile> files = [] {
        std::vector<StdlibFile> out;
        std::error_code ec;
        std::vector<std::filesystem::path> paths;
        for (const auto& e : std::filesystem::directory_iterator(Options::ShaderPath, ec))
            if (e.path().extension() == ".glsl" && !stdlibHidden(e.path().filename().string()))
                paths.push_back(e.path());
        std::sort(paths.begin(), paths.end());

        static const std::regex fn(R"(^(void|bool|int|float|[iu]?vec[234]|mat[234]|Ink)\s+(\w+)\s*\(([^)]*)\))");
        static const std::regex def(R"(^#define\s+([A-Z_][A-Z0-9_]*)\s+(.*\S))");
        static const std::regex space(R"(\s+)");
        // keyframe arguments are written as names, which the compile replaces
        static const std::pair<std::regex, const char*> kf[] = {
            {std::regex(R"(\bint from_kf\b)"), "\"from\""},
            {std::regex(R"(\bint to_kf\b)"), "\"to\""},
            {std::regex(R"(\bint kf\b)"), "\"keyframe\""},
        };
        for (const auto& p : paths) {
            StdlibFile f{p.filename().string(), {}};
            std::ifstream in(p);
            std::string line;
            std::set<std::string> seen;
            while (std::getline(in, line)) {
                std::smatch m;
                StdlibEntry e;
                if (std::regex_search(line, m, fn)) {
                    std::string args = std::regex_replace(m[3].str(), space, " ");
                    for (const auto& [re, name] : kf)
                        args = std::regex_replace(args, re, name);
                    e = {m[2].str(), m[1].str() + " " + m[2].str() + "(" + args + ")"};
                } else if (std::regex_search(line, m, def)) {
                    std::string value = m[2].str();
                    value = value.substr(0, value.find("//"));
                    value.erase(value.find_last_not_of(' ') + 1);
                    e = {m[1].str(), m[1].str() + " " + value};
                } else {
                    continue;
                }
                if (seen.insert(e.signature).second)
                    f.entries.push_back(std::move(e));
            }
            if (!f.entries.empty())
                out.push_back(std::move(f));
        }
        return out;
    }();
    return files;
}

void stdlibTips(const DocTexts& docs, Mono mono) {
    if (!section("Functions of slope", true))
        return;
    if (!filtering())
        wrapped(theme::Muted, "Write #include <file.glsl> to use a file of slope, and #include \"file.glsl\" for a file of the project.");
    ImGui::Indent();
    for (const auto& f : stdlib()) {
        if (!section(("<" + f.file + ">").c_str(), false))
            continue;
        if (!filtering() && level() != Level::Words)
            wrapped(theme::Text, docs.stdlib.of("files", f.file));
        const std::string name = std::filesystem::path(f.file).stem().string();
        for (const auto& e : f.entries)
            signatureRow(e.signature, docs.stdlib.of(name, e.name), mono);
    }
    ImGui::Unindent();
}

void pageTips(const DocTexts::Page& page, Mono mono) {
    if (level() == Level::Examples && !filtering() && section("Example", true))
        codeBlock(page.example, mono);
    for (const auto& s : page.sections) {
        if (!section(s.title.c_str(), true))
            continue;
        if (!s.about.empty() && level() != Level::Words && !filtering())
            wrapped(theme::Text, s.about);
        for (const auto& [signature, does] : s.rows)
            signatureRow(signature, does, mono);
        if (!s.example.empty() && level() == Level::Examples && !filtering())
            codeBlock(s.example, mono);
    }
}

} // namespace

bool WritingTips::available(const std::filesystem::path& file) {
    return kindOf(file) != Kind::None;
}

std::optional<Edit> WritingTips::draw(const std::filesystem::path& file, const std::string& text, size_t cursor,
                                      ImFont* font, float px) {
    const DocTexts& docs = DocTexts::get();
    const Mono mono{font, px};
    topBar(kindOf(file) == Kind::Deck);
    std::optional<Edit> edit;
    // the top bar stays in place when you scroll
    ImGui::BeginChild("texts");
    ImGui::Indent(8);
    wrapped(kWrong, docs.error);
    switch (kindOf(file)) {
    case Kind::Deck:
        edit = deckTips(text, cursor, docs, mono);
        break;
    case Kind::Shader:
        pageTips(docs.shader, mono);
        stdlibTips(docs, mono);
        break;
    case Kind::Snippet:
        pageTips(docs.snippet, mono);
        break;
    case Kind::Python:
        pageTips(docs.python, mono);
        break;
    case Kind::None:
        break;
    }
    ImGui::Unindent(8);
    ImGui::EndChild();
    return edit;
}

} // namespace slope
