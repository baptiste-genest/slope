#include "content/screen_primitives/shapes/Box.h"
#include "content/screen_primitives/layout/Canvas.h"

namespace slope {

vec2 FixedBox::getSize() const {
    vec2 rslt = size;
    auto W = Canvas::size();
    return vec2(rslt(0) * W.x, rslt(1) * W.y);
}

void Box::drawBox(const vec2& pos, const vec2& size, Color c, float roundness, float alpha) const {
    auto color = c.getImColor();
    color.Value.w *= alpha;

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    vec2 pmin = pos - size * 0.5;
    vec2 pmax = pos + size * 0.5;

    draw_list->AddRectFilled(
        Canvas::toScreen(pmin),
        Canvas::toScreen(pmax),
        color, roundness * float(Canvas::pixelScale()));
}

EnglobingBox::EnglobingParams EnglobingBox::ComputeEnglobing(const std::vector<InsideType>& primitives) const {
    if (primitives.empty()) {
        EnglobingParams params;
        params.bbox = vec2(0, 0);
        params.pos = vec2(0, 0);
        params.min_depth = getDepth() + 1;
        return params;
    }

    vec2 minCorner = vec2(1000, 1000);
    vec2 maxCorner = -vec2(1000, 1000);

    for (const auto& primitive : primitives) {
        vec2 pos = primitive.second.getPosition();
        vec2 size = primitive.first->getRelativeSize() * primitive.second.getScale();
        minCorner = minCorner.cwiseMin(pos - size * 0.5);
        maxCorner = maxCorner.cwiseMax(pos + size * 0.5);
    }
    maxCorner.array() += padding;
    minCorner.array() -= padding;

    int min_depth = std::numeric_limits<int>::max();
    for (const auto& primitive : primitives) {
        min_depth = std::min(min_depth, primitive.first->getDepth());
    }

    EnglobingParams params;
    params.bbox = maxCorner - minCorner;
    params.pos = (maxCorner + minCorner) * 0.5;
    params.min_depth = min_depth;

    return params;
}

} // namespace slope
