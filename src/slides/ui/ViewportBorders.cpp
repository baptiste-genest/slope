#include "slides/ui/ViewportBorders.h"
#include "content/screen_primitives/layout/Anchor.h"
#include <algorithm>

namespace {

using namespace slope;

constexpr ImU32 border_color = IM_COL32(80, 180, 255, 200), lit_color = IM_COL32(255, 170, 40, 255);

LabelAnchorPtr labelOf(const StateInSlide& sis) { return std::dynamic_pointer_cast<LabelAnchor>(sis.anchor); }

struct Box {
    vec2 lo, hi;
    Box(const ViewportPtr& v, const StateInSlide& sis) {
        const vec2 c = sis.getPosition(), h = 0.5 * sis.getScale() * v->getExtent();
        lo = c - h;
        hi = c + h;
    }
    scalar at(int axis, int side) const { return side < 0 ? lo(axis) : side > 0 ? hi(axis) : 0.5 * (lo(axis) + hi(axis)); }
};

} // namespace

slope::ViewportBorders::Grip slope::ViewportBorders::find(const Slide& slide, const vec2& p) {
    const auto S = Canvas::size();
    const vec2 reach(10 * Canvas::pixelScale() / S.x, 10 * Canvas::pixelScale() / S.y);
    auto sorted = slide.getDepthSorted();
    for (auto it = sorted.rbegin(); it != sorted.rend(); ++it) {
        const auto v = std::dynamic_pointer_cast<Viewport>(it->first);
        if (!v || !labelOf(it->second))
            continue;
        const Box b(v, it->second);
        if ((p.array() < (b.lo - reach).array()).any() || (p.array() > (b.hi + reach).array()).any())
            continue;
        Grip g{v};
        for (int i = 0; i < 2; i++) {
            const scalar lo = std::abs(p(i) - b.lo(i)), hi = std::abs(p(i) - b.hi(i));
            if (std::min(lo, hi) < reach(i))
                g.side[i] = lo < hi ? -1 : 1;
        }
        if (g.side[0] || g.side[1])
            return g;
    }
    return {};
}

void slope::ViewportBorders::resize(const Slide& slide, const vec2& p) const {
    const auto& v = held.viewport;
    const auto& sis = slide.at(v);
    const auto label = labelOf(sis);
    constexpr scalar snap = 0.007, smallest = 0.03;
    // sides of the other items and of the slide
    std::vector<scalar> lines[2] = {{0, 0.5, 1}, {0, 0.5, 1}};
    for (const auto& [other, state] : slide.getScreenPrimitives()) {
        const auto l = labelOf(state);
        // what follows this viewport would snap it to itself
        if (other == v || (l && l->getLabel() == label->getLabel()) || other->getAnchor() == v->getAnchor() || state.anchor == v->getAnchor())
            continue;
        vec2 lo, hi;
        other->getBoundingBox(lo, hi);
        for (int i = 0; i < 2; i++)
            for (scalar q : {lo(i), hi(i)})
                lines[i].push_back(q);
    }
    AnchorState s = label->readFromLabel();
    const Box b(v, sis);
    vec2 extent = v->getExtent();
    for (int i = 0; i < 2; i++) {
        const int side = held.side[i];
        if (side == 0)
            continue;
        const scalar fixed = b.at(i, -side);
        scalar to = p(i) + offset(i);
        const scalar nearest = *std::min_element(lines[i].begin(), lines[i].end(), [&](scalar x, scalar y) { return std::abs(x - to) < std::abs(y - to); });
        if (std::abs(nearest - to) < snap) {
            to = nearest;
            const vec2 from = i == 0 ? vec2(to, 0) : vec2(0, to), end = i == 0 ? vec2(to, 1) : vec2(1, to);
            ImGui::GetWindowDrawList()->AddLine(Canvas::toScreen(from), Canvas::toScreen(end), border_color, 1.0f);
        }
        if ((to - fixed) * side < smallest)
            to = fixed + side * smallest;
        (i == 0 ? s.x : s.y) += 0.5 * (to - b.at(i, side));
        extent(i) = std::abs(to - fixed) / sis.getScale();
    }
    s.w = extent(0);
    s.h = extent(1);
    label->writeToSession(s);
}

void slope::ViewportBorders::draw(const Slide& slide, const Grip& lit) {
    auto* dl = ImGui::GetWindowDrawList();
    const float unit = float(Canvas::pixelScale());
    for (const auto& [p, sis] : slide.getDepthSorted()) {
        const auto v = std::dynamic_pointer_cast<Viewport>(p);
        // the full scene has no border until it has a place
        if (!v || (v->isMain() && !labelOf(sis)))
            continue;
        const Box b(v, sis);
        dl->AddRect(Canvas::toScreen(b.lo), Canvas::toScreen(b.hi), border_color, 0, 0, 2 * unit);
        if (!labelOf(sis))
            continue;
        for (int x = -1; x <= 1; x++)
            for (int y = -1; y <= 1; y++) {
                if (x == 0 && y == 0)
                    continue;
                const bool on = v == lit.viewport && x == lit.side[0] && y == lit.side[1];
                const ImVec2 c = Canvas::toScreen(vec2(b.at(0, x), b.at(1, y)));
                const float r = (on ? 9 : 6) * unit;
                if (on && (x == 0 || y == 0))
                    dl->AddLine(Canvas::toScreen(vec2(b.at(0, x ? x : -1), b.at(1, y ? y : -1))),
                                Canvas::toScreen(vec2(b.at(0, x ? x : 1), b.at(1, y ? y : 1))), lit_color, 4 * unit);
                dl->AddRectFilled(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), on ? lit_color : border_color);
            }
    }
}

bool slope::ViewportBorders::any(const Slide& slide) {
    return std::any_of(slide.begin(), slide.end(), [](const auto& p) { return std::dynamic_pointer_cast<Viewport>(p.first) && labelOf(p.second); });
}

void slope::ViewportBorders::handle(const Slide& slide, DragEditor& editor, bool active) {
    const auto& io = ImGui::GetIO();
    if (!visible || !active || !io.MouseDown[0] || (held.viewport && !slide.contains(held.viewport)))
        release();
    if (!visible)
        return;

    const vec2 p = Canvas::fromScreen(io.MousePos);
    Grip lit = held;
    // with Ctrl, a click selects the whole viewport
    if (active && !held.viewport && !io.KeyCtrl && !(io.MouseDown[0] && !io.MouseClicked[0]))
        lit = find(slide, p);
    if (lit.viewport) {
        // before the click, so the camera under the border does not turn
        ImGui::SetNextFrameWantCaptureMouse(true);
        ImGui::SetMouseCursor(!lit.side[1]                     ? ImGuiMouseCursor_ResizeEW
                              : !lit.side[0]                   ? ImGuiMouseCursor_ResizeNS
                              : lit.side[0] == lit.side[1] ? ImGuiMouseCursor_ResizeNWSE
                                                               : ImGuiMouseCursor_ResizeNESW);
    }
    if (lit.viewport && io.MouseClicked[0]) {
        held = lit;
        moved = false;
        before = labelOf(slide.at(held.viewport))->readFromLabel();
        const Box b(held.viewport, slide.at(held.viewport));
        for (int i = 0; i < 2; i++)
            offset(i) = b.at(i, held.side[i]) - p(i);
    } else if (held.viewport && (moved || io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
        if (!moved)
            editor.addUndo(labelOf(slide.at(held.viewport))->getLabel(), before);
        moved = true;
        resize(slide, p);
    }
    draw(slide, lit);
}
