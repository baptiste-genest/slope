#include "content/screen_primitives/text/Text.h"
#include "content/screen_primitives/layout/Canvas.h"
#include <cfloat>

namespace slope {

// Font height in pixels for a slide of height 1080.
static constexpr float kDesignSize = 27.f;

static float fontSize() { return kDesignSize * float(Canvas::pixelScale()); }

static ImVec2 sizeOf(const std::string& s) {
    return ImGui::GetFont()->CalcTextSizeA(fontSize(), FLT_MAX, 0.f, s.c_str());
}

Text::TextPtr Text::Add(const std::string& content) {
    TextPtr rslt = NewPrimitive<Text>();
    rslt->content = content;
    return rslt;
}

void Text::display(const StateInSlide& sis) const {
    const ImVec2 size = sizeOf(content);
    // ink follows the background, as the rest of the HUD already does
    const auto& bg = Canvas::background;
    const ImU32 ink = ImGui::ColorConvertFloat4ToU32(ImVec4(1.f - bg[0], 1.f - bg[1], 1.f - bg[2], sis.getAlpha()));
    const auto P = sis.getAbsolutePosition();
    const ImVec2 corner(P.x - size.x * 0.5f, P.y - size.y * 0.5f);
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), fontSize(), corner, ink, content.c_str());
    // ImGui item, so that the caller can get its rectangle
    ImGui::SetCursorScreenPos(corner);
    ImGui::Dummy(size);
}

void Text::playIntro(const TimeObject&, const StateInSlide& sis) {
    display(sis);
}

void Text::playOutro(const TimeObject&, const StateInSlide& sis) {
    display(sis);
}

Primitive::Size Text::getSize() const {
    const ImVec2 size = sizeOf(content);
    return Size(size.x, size.y);
}

} // namespace slope
