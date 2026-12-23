#include "slides/ui/EditorTheme.h"
#include "content/config/Options.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace slope::theme {

namespace {

struct Palette {
    const char* name;
    int title, background, surface, raised, hovered;
    int text, muted, comment;
    int cyan, orange, purple, green, pink, yellow, red;
};

// clang-format off
constexpr Palette kPalettes[] = {
    {"Dracula",          0x191A21, 0x21222C, 0x282A36, 0x44475A, 0x6272A4, 0xF8F8F2, 0xB6B9C9, 0x8693C2, 0x8BE9FD, 0xFFB86C, 0xBD93F9, 0x50FA7B, 0xFF79C6, 0xF1FA8C, 0xFF7366},
    {"One Dark",         0x1B1E24, 0x21252B, 0x282C34, 0x3E4451, 0x546178, 0xDCDFE4, 0xABB2BF, 0x8E98B0, 0x56B6C2, 0xD19A66, 0xC678DD, 0x98C379, 0xE58AB8, 0xE5C07B, 0xF07A83},
    {"Nord",             0x242933, 0x2B303B, 0x2E3440, 0x434C5E, 0x4C6A94, 0xECEFF4, 0xCBD2DF, 0x94A1BB, 0x88C0D0, 0xE0A080, 0xC4A2BE, 0xA3BE8C, 0x8FB4DB, 0xEBCB8B, 0xE58A92},
    {"Gruvbox",          0x1B1D1E, 0x1D2021, 0x282828, 0x504945, 0x665C54, 0xEBDBB2, 0xCFBF9F, 0xA39582, 0x83C0A8, 0xFE8019, 0xD3869B, 0xB8BB26, 0xFB6A55, 0xFABD2F, 0xFB6A55},
    {"Monokai",          0x191A16, 0x1F201B, 0x272822, 0x49483E, 0x75715E, 0xF8F8F2, 0xC9C8BB, 0x9A957E, 0x66D9EF, 0xFD971F, 0xB794FF, 0xA6E22E, 0xFF5C93, 0xE6DB74, 0xFF6B6B},
    {"Solarized dark",   0x001F27, 0x002B36, 0x073642, 0x1D4F5C, 0x2F6673, 0xDCE3E3, 0xA9B7B8, 0x8FA5AA, 0x3FB5AC, 0xE88A4A, 0x9AA0E8, 0xA3B51F, 0xEE85B4, 0xCFA12A, 0xF0716C},
    {"Solarized light",  0xE4DDC8, 0xEEE8D5, 0xFDF6E3, 0xD9D2BC, 0xBFC9C2, 0x2F444B, 0x4F646B, 0x566669, 0x1A736D, 0xB04311, 0x5258A8, 0x5C6B00, 0xB52A6E, 0x856200, 0xC4281F},
    {"GitHub light",     0xE1E4E8, 0xF6F8FA, 0xFFFFFF, 0xD8DEE4, 0xB6D4FA, 0x1F2328, 0x4B535D, 0x5F6975, 0x0550AE, 0x953800, 0x6F42C1, 0x116329, 0xBF2A5F, 0x0A5078, 0xC0232C},
};
// clang-format on

// Color from a hex value such as 0x282A36.
ImVec4 rgb(int hex) {
    return ImVec4(((hex >> 16) & 0xFF) / 255.f, ((hex >> 8) & 0xFF) / 255.f, (hex & 0xFF) / 255.f, 1.f);
}

ImVec4 faded(ImVec4 c, float alpha) {
    c.w = alpha;
    return c;
}

int apply(int index) {
    const Palette& p = kPalettes[index];
    const std::pair<ImVec4*, int> colors[] = {
        {&Title, p.title}, {&Background, p.background}, {&Surface, p.surface}, {&Raised, p.raised},
        {&Hovered, p.hovered}, {&Text, p.text}, {&Muted, p.muted}, {&Comment, p.comment},
        {&Cyan, p.cyan}, {&Orange, p.orange}, {&Purple, p.purple}, {&Green, p.green},
        {&Pink, p.pink}, {&Yellow, p.yellow}, {&Red, p.red},
    };
    for (const auto& [color, hex] : colors)
        *color = rgb(hex);
    return index;
}

int current = apply(0);

std::filesystem::path file() { return std::filesystem::path(Options::CachePath) / "editor_palette"; }

int pushed = 0;

} // namespace

const std::vector<std::string>& palettes() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> n;
        for (const auto& p : kPalettes)
            n.push_back(p.name);
        return n;
    }();
    return names;
}

int selected() { return current; }

void select(int index) {
    current = apply(std::clamp(index, 0, int(std::size(kPalettes)) - 1));
    std::ofstream(file()) << palettes()[current];
}

void load() {
    std::string name;
    std::ifstream in(file());
    std::getline(in, name);
    const auto it = std::find(palettes().begin(), palettes().end(), name);
    if (it != palettes().end())
        current = apply(int(it - palettes().begin()));
}

void push(float bg_alpha) {
    const std::pair<ImGuiCol, ImVec4> colors[] = {
        {ImGuiCol_WindowBg, faded(Background, bg_alpha)},
        {ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0)},
        {ImGuiCol_PopupBg, faded(Background, 0.97f)},
        {ImGuiCol_ModalWindowDimBg, ImVec4(0, 0, 0, 0.35f)},
        {ImGuiCol_TitleBg, Title},
        {ImGuiCol_TitleBgActive, Title},
        {ImGuiCol_TitleBgCollapsed, Title},
        {ImGuiCol_Border, Raised},
        {ImGuiCol_Separator, Raised},
        {ImGuiCol_Text, Text},
        {ImGuiCol_TextDisabled, Muted},
        {ImGuiCol_Header, faded(Raised, 0.85f)},
        {ImGuiCol_HeaderHovered, faded(Hovered, 0.85f)},
        {ImGuiCol_HeaderActive, Hovered},
        {ImGuiCol_Button, Raised},
        {ImGuiCol_ButtonHovered, Hovered},
        {ImGuiCol_ButtonActive, Purple},
        {ImGuiCol_FrameBg, Surface},
        {ImGuiCol_FrameBgHovered, Raised},
        {ImGuiCol_FrameBgActive, Raised},
        {ImGuiCol_CheckMark, Green},
        {ImGuiCol_SliderGrab, Purple},
        {ImGuiCol_SliderGrabActive, Pink},
        {ImGuiCol_TextSelectedBg, Raised},
        {ImGuiCol_InputTextCursor, Text},
        {ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0)},
        {ImGuiCol_ScrollbarGrab, Raised},
        {ImGuiCol_ScrollbarGrabHovered, Hovered},
        {ImGuiCol_ScrollbarGrabActive, Purple},
        {ImGuiCol_ResizeGrip, faded(Raised, 0.6f)},
    };
    pushed = int(std::size(colors));
    for (const auto& [col, value] : colors)
        ImGui::PushStyleColor(col, value);
}

void pop() { ImGui::PopStyleColor(pushed); }

} // namespace slope::theme
