#include "slides/ui/HUD.h"
#include "polyscope/polyscope.h"
#include "imgui.h"
#include <set>
#include <cmath>

void slope::HUD::initialize(int n_slides, const std::function<std::string(int)>& get_title, int bonus_start) {
    slide_numbers.resize(n_slides);
    title_ends.assign(n_slides, false);
    std::set<std::string> done;
    for (int i = 0; i + 1 < n_slides; i++)
        title_ends[i] = get_title(i) != get_title(i + 1);

    for (int i = 0; i < n_slides; i++) {
        if (bonus_start >= 0 && i >= bonus_start) {
            slide_numbers[i] = -1;
            continue;
        }
        done.insert(get_title(i));
        slide_numbers[i] = int(done.size()) - 1;
    }
    int nb_distinct = int(done.size());

    slide_number_display.resize(nb_distinct);
    for (int i = 0; i < nb_distinct; i++) {
        auto label = std::to_string(i + 1) + "/" + std::to_string(nb_distinct);
        slide_number_display[i] = PlaceBottomRight(Text::Add(label), 0.01);
    }
}

void slope::HUD::drawSlideNumber(size_t current_slide) const {
    if (current_slide >= slide_numbers.size() || slide_numbers[current_slide] < 0)
        return;
    const auto& DSN = slide_number_display[slide_numbers[current_slide]];
    DSN.first->play(TimeObject(), DSN.second);
    if (!title_ends[current_slide])
        return;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const auto& bg = Canvas::background;
    const ImU32 ink = ImGui::ColorConvertFloat4ToU32(ImVec4(1.f - bg[0], 1.f - bg[1], 1.f - bg[2], 0.35f));
    ImGui::GetWindowDrawList()->AddLine(ImVec2(a.x, b.y), b, ink, 1.5f * float(Canvas::pixelScale()));
}

void slope::HUD::drawGizmoMode(const std::string& what) const {
    auto* dl = ImGui::GetWindowDrawList();
    auto S = Canvas::size();

    auto& bg = Canvas::background;
    auto inv = [](float f) { return (int)((1.0f - f) * 255 + 0.5f); };
    ImU32 col = IM_COL32(inv(bg[0]), inv(bg[1]), inv(bg[2]), 200);

    std::string label = "gizmo mode : " + what;
    float size = 40.f * float(Canvas::pixelScale());
    dl->AddText(ImGui::GetFont(), size, Canvas::toScreen(vec2(0.02, 0.02)), col, label.c_str());
}

void slope::HUD::notify(const std::string& text) {
    notice = text;
    notice_start = Time::now();
}

void slope::HUD::drawNotice() const {
    if (notice.empty())
        return;
    const float left = 2.f - float(TimeFrom(notice_start));
    if (left <= 0)
        return;
    const float alpha = std::min(1.f, 2 * left), size = 28.f * float(Canvas::pixelScale());
    const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, notice.c_str());
    const ImVec2 c = Canvas::toScreen(vec2(0.5, 0.95));
    const ImVec2 lo(c.x - 0.5f * text.x, c.y - 0.5f * text.y), pad(0.6f * size, 0.3f * size);
    auto* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(lo.x - pad.x, lo.y - pad.y), ImVec2(lo.x + text.x + pad.x, lo.y + text.y + pad.y), IM_COL32(30, 30, 30, int(220 * alpha)), 0.3f * size);
    dl->AddText(ImGui::GetFont(), size, lo, IM_COL32(255, 255, 255, int(255 * alpha)), notice.c_str());
}

void slope::HUD::drawPaused() const {
    const auto S = Canvas::size();
    const ImVec2 at = Canvas::toScreen(vec2(0.98, 0.03));
    const float h = S.y * 0.02f, w = h * 0.3f;
    const auto& bg = Canvas::background;
    auto inv = [](float f) { return (int)((1.0f - f) * 255 + 0.5f); };
    const ImU32 col = IM_COL32(inv(bg[0]), inv(bg[1]), inv(bg[2]), 110);
    for (int i = 0; i < 2; i++) {
        const float x = at.x - w - i * 2 * w;
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, at.y), ImVec2(x + w, at.y + h), col);
    }
}

void slope::HUD::drawPauseIndicator(float elapsed, float duration) const {
    float remaining = 1.0f - elapsed / duration;

    auto* dl = ImGui::GetWindowDrawList();
    auto S = Canvas::size();

    constexpr float padding = 0.02f;
    constexpr float norm_y = 1.0f - 0.07f;
    const float thickness = 2.5f * float(Canvas::pixelScale());
    constexpr int segments = 48;

    float radius = S.y * 0.012f;
    const ImVec2 O = Canvas::origin();
    ImVec2 center(O.x + S.x * (1.0f - padding) - radius, O.y + S.y * norm_y);

    auto& bg = Canvas::background;
    auto inv = [](float f) { return (int)((1.0f - f) * 255 + 0.5f); };
    ImU32 col_dim = IM_COL32(inv(bg[0]), inv(bg[1]), inv(bg[2]), 50);
    ImU32 col_full = IM_COL32(inv(bg[0]), inv(bg[1]), inv(bg[2]), 220);

    dl->AddCircle(center, radius, col_dim, segments, thickness);

    if (remaining > 0.0f) {
        constexpr float start = -M_PI * 0.5f;
        dl->PathArcTo(center, radius, start, start + remaining * 2.0f * M_PI, segments);
        dl->PathStroke(col_full, false, thickness);
    }
}

std::filesystem::path slope::HUD::drawReloadErrors(
    const std::map<std::filesystem::path, std::string>& errors) const {
    std::filesystem::path clicked;
    if (errors.empty())
        return clicked;

    const ImVec2 S = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(S.x * 0.01f, S.y * 0.99f), ImGuiCond_Always, ImVec2(0.f, 1.f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##reload_errors", nullptr, flags)) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.55f, 0.45f, 1.f));
        ImGui::Text("! %d file%s failed to reload", int(errors.size()), errors.size() > 1 ? "s" : "");
        int shown = 0;
        for (const auto& [file, msg] : errors) {
            if (shown++ == 3) {
                ImGui::TextDisabled("+%d more", int(errors.size()) - 3);
                break;
            }
            std::string first = msg.substr(0, msg.find('\n'));
            if (first.size() > 90)
                first = first.substr(0, 87) + "...";
            ImGui::PushID(file.string().c_str());
            if (ImGui::Selectable((file.filename().string() + "   " + first).c_str()))
                clicked = file;
            ImGui::PopID();
        }
        ImGui::PopStyleColor();
    }
    ImGui::End();
    return clicked;
}
