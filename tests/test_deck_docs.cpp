// Checks the texts of the Documentation panel against the deck, and the changes that its clicks make in the text.
#include "slope.h"
#include "slides/deck/DeckLoader.h"
#include "slides/deck/items/DeckItem.h"
#include "slides/deck/items/DeckText.h"
#include "slides/deck/items/ProjectNames.h"
#include "slides/ui/DocTexts.h"

#include "yaml-cpp/yaml.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>

namespace fs = std::filesystem;
using namespace slope;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void fail(const std::string& what)
{
    std::cerr << what << std::endl;
    failures++;
}

static bool accepts(const ItemSpec& spec, const std::string& key)
{
    return spec.fields.count(key) || (spec.type == "arrow" && arrowFields().count(key));
}

// Checks every item written in an example.
static void checkItems(const YAML::Node& items, const std::string& where)
{
    if (!items.IsSequence())
        return fail(where + ": the example is not a list of items");
    for (const auto& item : items) {
        if (item.IsScalar() && item.as<std::string>() == "step")
            continue;
        json keys = json::object();
        for (const auto& kv : item)
            keys[kv.first.as<std::string>()] = nullptr;
        const ItemSpec* spec = findItemSpec(keys);
        if (!spec) {
            fail(where + ": unknown item in the example");
            continue;
        }
        for (const auto& [key, v] : keys.items())
            if (key != spec->type && !accepts(*spec, key))
                fail(where + ": the example has the unknown key " + key);
        const YAML::Node value = item[spec->type];
        if (spec->type == "arrow" && value.IsMap())
            for (const auto& kv : value)
                CHECK(arrowFields().count(kv.first.as<std::string>()));
        if (spec->type == "box" || spec->type == "stack")
            checkItems(value, where);
    }
}

static void testTexts()
{
    const DocTexts& docs = DocTexts::get();
    if (!docs.error.empty())
        fail(docs.error);
    auto checkKey = [](const std::string& where, const DocTexts::Key& k) {
        if (k.does.empty())
            fail(where + "." + k.name + " has no text");
        if (!k.names.empty() && !ProjectNames::known(k.names))
            fail(where + "." + k.name + " suggests unknown names: " + k.names);
    };
    for (const auto& spec : itemSpecs()) {
        const auto it = docs.items.find(spec.type);
        if (it == docs.items.end()) {
            fail(spec.type + " has no text");
            continue;
        }
        const auto& d = it->second;
        if (d.does.empty() || d.value.takes.empty())
            fail(spec.type + " needs value and does");
        if (!d.value.names.empty() && !ProjectNames::known(d.value.names))
            fail(spec.type + " suggests unknown names: " + d.value.names);
        auto fields = spec.fields;
        if (spec.type == "arrow")
            fields.insert(arrowFields().begin(), arrowFields().end());
        fields.erase(spec.type);
        for (const auto& f : fields)
            if (!docs.find(spec, f))
                fail(spec.type + "." + f + " has no text");
        for (const auto& k : d.keys) {
            checkKey(spec.type, k);
            if (!accepts(spec, k.name))
                fail(spec.type + "." + k.name + " has a text, but the deck does not accept it");
        }
        // an example places with labels and takes its colors from params
        if (std::regex_search(d.example, std::regex("(at|pos|axis|from|to|point|sun): \\[|\"#[0-9a-f]{6}\"|(scale|angle): [0-9]")))
            fail(spec.type + ": the example has a position, a size or a color written as a number");
        if (!d.example.empty())
            checkItems(YAML::Load(std::regex_replace(d.example, std::regex("(only_here|no_shadow)"), "$1: true")), spec.type);
    }
    for (const auto& [type, d] : docs.items) {
        const auto& all = itemSpecs();
        if (std::none_of(all.begin(), all.end(), [&](const auto& s) { return s.type == type; }))
            fail(type + " has a text, but it is not an item");
    }
    for (const auto* keys : {&docs.screen, &docs.scene, &docs.file, &docs.frame, &docs.marks, &docs.config})
        for (const auto& k : *keys)
            checkKey("shared", k);
    for (const auto& name : deckTopLevelKeys())
        CHECK(std::any_of(docs.file.begin(), docs.file.end(), [&](const auto& k) { return k.name == name; }));
    CHECK(!docs.shader.sections.empty() && !docs.snippet.sections.empty() && !docs.stdlib.sections.empty() && !docs.python.sections.empty());
    CHECK(!docs.python.example.empty() && !docs.cpp.example.empty());
    CHECK(YAML::Load(docs.example)["slides"].IsSequence());
}

// Applies a change to the text.
static std::string with(std::string text, const DeckText::Edit& e) { return text.replace(e.begin, e.end - e.begin, e.text); }

// Builds a slide with each example that needs no file and no window.
static void testExamples()
{
    polyscope::init("openGL_mock");
    const fs::path dir = fs::temp_directory_path() / "slope_deck_examples_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "cache");
    Options::ProjectDataPath = Options::ProjectViewsPath = dir.string() + "/";
    Options::CachePath = normalizedDir(dir / "cache");
    std::ofstream(dir / "front.json") << R"({"fov":45.0,"viewMat":[1,0,0,0,0,1,0,0,0,0,1,-3,0,0,0,1]})";
    fs::copy_file(dir / "front.json", dir / "side.json");
    std::ofstream(dir / "snippets.lua") << "--- wave\nreturn function(p) return vec3(p.x, p.y, 0) end\n--- helix\nreturn function(s) return vec3(s, 0, 0) end\n--- orbit\nreturn vec3(0, 0, 1)\n--- model\nreturn function(x) return x end\n";
    for (const char* f : {"ours.csv", "samples.csv"})
        std::ofstream(dir / f) << "0,0.9\n5,0.4\n10,0.1\n";
    DeckLoader deck;
    deck.registerObject("bunny", Point::Add(vec(0, 0, 0), 0.1));
    for (const auto& [type, d] : DocTexts::get().items) {
        if (d.example.empty() || std::set<std::string>{"image", "gif", "video", "webcam", "code", "algo", "mesh", "cloud", "shader", "stack", "load"}.count(type))
            continue;
        std::string body = "snippets: snippets.lua\nslides:\n  - frame:\n      - latex: hello\n        id: intro\n      - latex: other\n        id: figure\n      - title: hello\n        id: title\n";
        if (type != "board")
            body += "      - board: error\n";
        // a place next to another item needs the size of the text, so it needs a window
        const std::string example = std::regex_replace(d.example, std::regex("\n *(below|above|right_of|left_of):[^\n]*"), "");
        body = with(body, DeckText::addItem(body, body.size() - 1, example));
        try {
            std::ofstream(dir / "deck.yaml") << body;
            deck.init(dir / "deck.yaml");
            SlideManager show;
            deck.build(show);
        } catch (const std::exception& e) {
            fail("the example of " + type + " does not load: " + e.what());
        }
    }
    fs::remove_all(dir);
}

static void testEdits()
{
    const std::string deck = "slides:\n"
                             "  - frame:\n"
                             "      - title: Hello   # my title\n"
                             "      - sun: morning\n"
                             "        softnes: 2\n"
                             "        only_here\n"
                             "\n"
                             "      - arrow: {from: a, to: [0.5, 0.2]}\n"
                             "        alpha: 0.5\n"
                             "      - arrow:\n"
                             "          from: a\n"
                             "          to: b\n"
                             "      - box:\n"
                             "          - latex: inside\n"
                             "            id: note\n"
                             "        padding: 0.1\n"
                             "      - laetx: oops\n";
    auto at = [&](const std::string& word) { return DeckText::itemAt(deck, deck.find(word)); };

    auto title = at("Hello");
    CHECK(title && title->type == "title" && title->at_cursor == "title");
    const auto* value = title->find("title");
    CHECK(deck.substr(value->value_begin, value->value_end - value->value_begin) == "Hello");
    CHECK(with(deck, DeckText::setValue(deck, *title, "title", "Bye")).find("- title: Bye   # my title\n") != std::string::npos);

    auto sun = at("softnes");
    CHECK(sun && sun->type == "sun" && sun->at_cursor == "softnes" && sun->find("only_here"));
    CHECK(with(deck, DeckText::addKey(deck, *sun, "floor", "auto")).find("        only_here\n        floor: auto\n\n") != std::string::npos);
    CHECK(DeckText::addKey(deck, *sun, "only_here", std::nullopt).text.empty());
    // an empty line below the keys is still in the item
    const size_t blank = deck.find("only_here\n\n") + 10;
    std::string spaces = deck;
    spaces.insert(blank, "        ");
    CHECK(DeckText::itemAt(spaces, blank + 8)->type == "sun");

    auto arrow = at("from: a, to");
    CHECK(arrow && arrow->type == "arrow" && arrow->braces && arrow->at_cursor == "from" && arrow->inner.size() == 2);
    CHECK(with(deck, DeckText::addKey(deck, *arrow, "bend", "0.2")).find("to: [0.5, 0.2], bend: 0.2}\n") != std::string::npos);
    CHECK(with(deck, DeckText::addKey(deck, *arrow, "depth", "1")).find("alpha: 0.5\n        depth: 1\n") != std::string::npos);
    auto tall = at("to: b");
    CHECK(tall && tall->type == "arrow" && tall->at_cursor == "to");
    CHECK(with(deck, DeckText::addKey(deck, *tall, "bend", "0.2")).find("          to: b\n          bend: 0.2\n") != std::string::npos);

    CHECK(at("id: note")->type == "latex");
    CHECK(at("padding")->type == "box");
    auto unknown = at("laetx");
    CHECK(unknown && unknown->type.empty() && unknown->keys[0].name == "laetx");

    // an example goes after the item, with its indentation
    CHECK(with(deck, DeckText::addItem(deck, deck.find("Hello"), "- latex: a\n  at: b")).find("# my title\n      - latex: a\n        at: b\n") != std::string::npos);
    const std::string fresh = "slides:\n  - frame:\n";
    CHECK(with(fresh, DeckText::addItem(fresh, fresh.size() - 1, "- step")) == "slides:\n  - frame:\n      - step\n");

    const std::string empty = "  - frame:\n      - sun:\n";
    const auto bare = DeckText::itemAt(empty, empty.find("sun"));
    CHECK(bare && bare->type == "sun");
    CHECK(with(empty, DeckText::setValue(empty, *bare, "sun", "fan")) == "  - frame:\n      - sun: fan\n");

    // every place of a text can be read, even in the middle of a word
    for (size_t n = 0; n <= deck.size(); n++) {
        const std::string part = deck.substr(0, n);
        for (size_t c = n > 60 ? n - 60 : 0; c <= n; c++)
            if (const auto item = DeckText::itemAt(part, c)) {
                const auto e = DeckText::addKey(part, *item, "alpha", "1");
                CHECK(e.begin <= e.end && e.end <= part.size());
                CHECK(!item->keys.empty());
            }
    }

    CHECK(DeckText::closest("softnes", {"softness", "darkness", "from"}) == "softness");
    CHECK(DeckText::closest("zzz", {"softness", "from"}).empty());
}

static void testNames()
{
    const fs::path dir = fs::temp_directory_path() / "slope_deck_docs_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "views");
    fs::create_directories(dir / "images");
    Options::ProjectDataPath = dir.string() + "/";
    Options::ProjectViewsPath = (dir / "views").string() + "/";
    for (const char* f : {"views/left.pos", "views/params.json", "views/front.json", "views/spot.transform", "images/a.png"})
        std::ofstream(dir / f) << "";
    using Names = std::vector<std::string>;
    const std::string deck = "- sun: fan\n- sun: none\n- latex: x\n  id: note\n- sun: [0, 0, 1]\n- board: fig\n";
    CHECK((ProjectNames::list("suns", deck) == Names{"fan"}));
    CHECK((ProjectNames::list("items", deck) == Names{"note"}));
    CHECK((ProjectNames::list("boards", deck) == Names{"fig"}));
    CHECK((ProjectNames::list("labels", deck) == Names{"left"}));
    CHECK((ProjectNames::list("transforms", deck) == Names{"spot"}));
    CHECK((ProjectNames::list("cameras", deck) == Names{"front"}));
    CHECK((ProjectNames::list("images", deck) == Names{"images/a.png"}));
    ProjectNames::setObjects({"thing"});
    CHECK((ProjectNames::list("objects", deck) == Names{"thing"}));
    fs::remove_all(dir);
}

int main()
{
    testTexts();
    testExamples();
    testEdits();
    testNames();
    if (failures == 0)
        std::cout << "deck docs : all checks passed" << std::endl;
    return failures ? 1 : 0;
}
