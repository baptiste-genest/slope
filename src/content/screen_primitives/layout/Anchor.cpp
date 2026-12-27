#include "content/screen_primitives/layout/Anchor.h"
#include "content/screen_primitives/layout/Canvas.h"
#include <spdlog/spdlog.h>
#include <random>

namespace slope {

AnchorPtr GlobalAnchor = AbsoluteAnchor::Add(vec2(0, 0));

std::set<std::string> LabelAnchor::takeFreshLabels() {
    std::set<std::string> out;
    out.swap(fresh_labels);
    return out;
}

// c q x y are left out, reading as several sounds or as another letter
static const std::string label_consonants = "bdfgklmnprstvz";
static const std::string label_vowels = "aeiou";

std::string LabelAnchor::suggestLabel() {
    static std::mt19937 rng{std::random_device{}()};
    auto pick = [](const std::string& from) {
        std::uniform_int_distribution<size_t> d(0, from.size() - 1);
        return from[d(rng)];
    };
    // enough tries that only a deck holding most of the 68600 names gives up
    for (int attempt = 0; attempt < 200; attempt++) {
        std::string l;
        for (int i = 0; i < 5; i++)
            l += (i % 2 == 0) ? pick(label_consonants) : pick(label_vowels);
        if (label_usage.count(l) || reserved_names.count(l))
            continue;
        if (io::file_exists(slope::Options::ProjectViewsPath + l + ".pos"))
            continue;
        return l;
    }
    return "";
}

// the size is written only for a viewport, so the other files do not change
static void writeState(std::ofstream& file, const AnchorState& s) {
    file << s.x << " " << s.y << " " << s.scale
         << " " << s.angle << " " << s.alpha;
    if (s.w > 0 && s.h > 0)
        file << " " << s.w << " " << s.h;
    file << std::endl;
}

void LabelAnchor::writeAtLabel(const AnchorState& s, bool overwrite) const {
    std::error_code ec;
    std::filesystem::create_directories(slope::Options::ProjectViewsPath, ec);
    std::string filepath = slope::Options::ProjectViewsPath + label + ".pos";
    bool exists = io::file_exists(filepath);
    if (!exists || overwrite) {
        if (!exists)
            created_labels.insert(label);
        fresh_labels.insert(label);
        std::ofstream file(filepath);
        if (!file.is_open()) {
            spdlog::error("could not open file {}", filepath);
            throw std::runtime_error("could not open file");
        }
        writeState(file, s);
    }
}

void LabelAnchor::reportLabelIssues() {
    // anchors whose .pos had to be created, almost always a mistyped label
    if (!created_labels.empty()) {
        std::string list;
        for (const auto& l : created_labels)
            list += (list.empty() ? "" : ", ") + l;
        spdlog::info("[labels] {} anchor(s) created at default position: {}",
                     created_labels.size(), list);
    }

    if (!unreadable_labels.empty()) {
        std::string list;
        for (const auto& l : unreadable_labels)
            list += (list.empty() ? "" : ", ") + l;
        spdlog::warn("[labels] {} anchor(s) had an unreadable .pos file: {}",
                     unreadable_labels.size(), list);
    }

    for (const auto& [lbl, n] : label_usage)
        if (n > 1)
            spdlog::warn("[labels] '{}' is used by {} anchors : they will sit on top of each other", lbl, n);

    // .pos files on disk that no anchor refers to any more, e.g. left behind
    // by a renamed or deleted primitive. Never deleted automatically.
    std::error_code ec;
    std::vector<std::string> orphans;
    for (const auto& e : std::filesystem::directory_iterator(slope::Options::ProjectViewsPath, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".pos")
            continue;
        const auto stem = e.path().stem().string();
        if (!label_usage.contains(stem))
            orphans.push_back(stem);
    }
    if (!orphans.empty()) {
        std::string list;
        for (const auto& l : orphans)
            list += (list.empty() ? "" : ", ") + l;
        spdlog::info("[labels] {} unused .pos file(s) in {}: {}",
                     orphans.size(), slope::Options::ProjectViewsPath, list);
    }
}

void LabelAnchor::writeToSession(const AnchorState& s) const {
    writeToSessionAt(label, s);
}

void LabelAnchor::writeToSessionAt(const std::string& label, const AnchorState& s) {
    session_cache[label] = s;
    dirty_labels.insert(label);
}

void LabelAnchor::saveAllDirty() {
    // labels that could not be written stay dirty, so the quit warning keeps
    // firing and a later save can still rescue them
    std::set<std::string> unsaved;
    for (const auto& lbl : dirty_labels) {
        auto it = session_cache.find(lbl);
        if (it == session_cache.end())
            continue;
        const auto& v = it->second;
        std::string filepath = slope::Options::ProjectViewsPath + lbl + ".pos";
        std::ofstream file(filepath);
        if (!file.is_open()) {
            spdlog::error("could not write {}", filepath);
            unsaved.insert(lbl);
            continue;
        }
        writeState(file, v);
    }
    dirty_labels = std::move(unsaved);
    if (dirty_labels.empty())
        spdlog::info("positions saved");
    else
        spdlog::error("{} position(s) could not be saved", dirty_labels.size());
}

bool LabelAnchor::hasDirty() {
    return !dirty_labels.empty();
}

AnchorState LabelAnchor::readFromLabel() const {
    auto it = session_cache.find(label);
    if (it != session_cache.end())
        return it->second;

    // this runs from getPos()/getScale(), i.e. several times per primitive per
    // frame, so whatever we resolve here must land in the cache
    AnchorState rslt;
    std::ifstream file(slope::Options::ProjectViewsPath + label + ".pos");
    if (!file.is_open() || !(file >> rslt.x >> rslt.y)) {
        // The file is normally created by the constructor. If it is missing or truncated,
        // the same defaults are used, so the presentation does not stop in the middle of a render.
        spdlog::error("could not read position of label '{}', using defaults", label);
        unreadable_labels.insert(label);
        rslt = AnchorState{};
        session_cache[label] = rslt;
        return rslt;
    }

    // every trailing field is optional, so a .pos written before it existed
    // keeps loading with that field at its default
    if (!(file >> rslt.scale))
        rslt.scale = 1;
    if (!(file >> rslt.angle))
        rslt.angle = 0;
    if (!(file >> rslt.alpha))
        rslt.alpha = 1;
    if (!(file >> rslt.w >> rslt.h))
        rslt.w = rslt.h = 0;

    session_cache[label] = rslt;
    return rslt;
}

vec2 WorldToScreen(const vec& p) {
    glm::vec4 pos = glm::vec4(p(0), p(1), p(2), 1);
    glm::vec4 screenPos = Canvas::canvasProjection() * polyscope::view::viewMat * pos;
    screenPos /= screenPos.w;
    screenPos = (screenPos + glm::vec4(1, 1, 1, 1)) / 2.f;
    screenPos.y = 1 - screenPos.y;
    return vec2(screenPos.x, screenPos.y);
}

vec ScreenToWorld(const vec2& p) {
    //compute pos such that WorldToScreen(pos) = p
    glm::vec4 pos = glm::vec4(p(0) * 2 - 1, 1 - p(1) * 2, 0, 1);
    glm::mat4 Mat = Canvas::canvasProjection() * polyscope::view::viewMat;
    glm::vec4 worldPos = glm::inverse(Mat) * pos;
    worldPos /= worldPos.w;
    return vec(worldPos.x, worldPos.y, worldPos.z);
}

} // namespace slope
