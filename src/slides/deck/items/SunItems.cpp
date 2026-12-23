#include "slides/deck/items/SunItems.h"
#include "content/authoring/Params.h"
#include "slides/deck/items/DeckItem.h"
#include "slides/deck/items/JsonRead.h"
#include <algorithm>
#include <cctype>
#include <numeric>

namespace slope {

using nlohmann::json;

// Edit distance between a and b.
static int typos(const std::string& a, const std::string& b) {
    std::vector<int> row(b.size() + 1);
    std::iota(row.begin(), row.end(), 0);
    for (size_t i = 1; i <= a.size(); i++) {
        int diagonal = row[0];
        row[0] = int(i);
        for (size_t j = 1; j <= b.size(); j++) {
            const int above = row[j];
            row[j] = std::min({above + 1, row[j - 1] + 1, diagonal + (a[i - 1] != b[j - 1])});
            diagonal = above;
        }
    }
    return row.back();
}

// "mornign" is a typo of "morning", but sun1 and sun2 are different names
static bool looksLike(const std::string& a, const std::string& b) {
    auto letters = [](std::string s) {
        std::erase_if(s, [](unsigned char c) { return std::isdigit(c); });
        return s;
    };
    const std::string x = letters(a), y = letters(b);
    return x != y && std::min(x.size(), y.size()) >= 4 && typos(x, y) <= 2;
}

static LiveVec readDirection(const json& v, const std::string& what) {
    const LiveVec d = readLiveVec(v, what);
    if (!d.live() && d.fixed.norm() < 1e-9)
        throw std::runtime_error("\"" + what + "\" is [0, 0, 0], which is not a direction");
    return d;
}

void SunItems::clear() { *this = SunItems(); }

static Sun::Floor readFloor(const json& v) {
    if (v == "none" || v == false)
        return {};
    if (v == "auto" || v == true)
        return {.automatic = true};
    return {.height = readLiveScalar(v, "floor")};
}

// Settings written in the deck. They have priority over the params.
static void readStyle(const json& item, Sun& s) {
    if (item.contains("darkness"))
        s.darkness = readLiveScalar(item["darkness"], "darkness");
    if (item.contains("softness"))
        s.softness = readLiveScalar(item["softness"], "softness");
    if (item.contains("floor"))
        s.floor = readFloor(item["floor"]);
    if (item.contains("floor_up"))
        s.floor_up = readDirection(item["floor_up"], "floor_up");
}

void SunItems::configure(const json& v) {
    Sun style;
    json name = v;
    if (v.is_object()) {
        for (const auto& [key, val] : v.items())
            if (key != "name" && key != "darkness" && key != "softness" && key != "floor" && key != "floor_up")
                throw std::runtime_error("unknown key \"" + key + "\" in the \"sun\" of \"config\". The keys are name, darkness, softness, floor and floor_up");
        readStyle(v, style);
        name = v.value("name", json());
    }
    Sun::ConfigureStyle(style);
    Sun::Configure(name.is_null() ? std::nullopt : std::optional(read({{"sun", name}})));
}

// Reads [x, y, z], the name of a snippet, or a new name, which creates a param for the direction.
Sun SunItems::read(const json& item) {
    const json& v = item["sun"];
    if (v == "none" || v == false)
        return Sun{.off = true, .only_here = readFlag(item, "only_here")};
    if (!v.is_string() && !v.is_array())
        throw std::runtime_error("\"sun\" takes a name, a direction [x, y, z], or none to turn the shadows off");
    Sun s;
    s.from = readDirection(v, "sun");
    const bool given = item.contains("from");
    if (s.from.live() && !Snippet::provides(s.from.snippet)) {
        const std::string& name = s.from.snippet;
        const bool fresh = !suns.count(name);
        if (fresh && !given && !Params::components(name) && !Params::isSaved(name)) {
            std::vector<std::string> known = Snippet::names();
            for (const auto& [other, start] : suns)
                known.push_back(other);
            for (const auto& other : known)
                if (looksLike(name, other)) {
                    deckWarn("\"sun: {}\" creates a new sun. Did you mean \"{}\"? If it is a new sun, add \"from\" to hide this warning", name, other);
                    break;
                }
        }
        std::optional<vec>& start = suns[name];
        if (given) {
            const vec from = readDirection(item["from"], "from").value();
            if (start && *start != from)
                deckWarn("sun \"{}\" has two \"from\", so the last one is used on every slide. Use another name to create another sun", name);
            start = from;
            Sun::Add(name, from);
        } else if (!Params::components(name))
            Sun::Add(name);
    } else if (given)
        deckWarn("\"from\" is ignored because \"sun: {}\" already has a direction",
                 v.is_string() ? v.get<std::string>() : v.dump());

    if (s.from.live())
        s = Sun::Named(s.from.snippet);
    readStyle(item, s);

    if (item.contains("fly")) {
        const json& f = item["fly"];
        if (!f.is_number() && !f.is_boolean())
            throw std::runtime_error("\"fly\" on a sun takes a number of seconds, or true for 1 second");
        s.fly = f.is_number() ? std::max<scalar>(f.get<scalar>(), 0) : f.get<bool>() ? 1 : 0;
    }
    s.only_here = readFlag(item, "only_here");
    return s;
}

} // namespace slope
