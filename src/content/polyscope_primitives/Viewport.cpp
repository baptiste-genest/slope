#include "content/polyscope_primitives/Viewport.h"
#include "content/polyscope_primitives/PolyscopePrimitive.h"
#include "polyscope/context.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <map>

namespace slope {

namespace {

std::vector<polyscope::view::ViewParameters>& parameters() { return polyscope::state::globalContext.viewportParameters; }

const vec2 default_extent(0.45, 0.7);

// polyscope only reads these when the rectangles are updated
void setRectangle(polyscope::view::ViewParameters& p, const std::array<float, 4>& r) {
    p.viewportRelativePosX = r[0];
    p.viewportRelativePosY = r[1];
    p.viewportRelativeWidth = r[2];
    p.viewportRelativeHeight = r[3];
}

} // namespace

std::vector<ViewportPtr>& Viewport::all() {
    static std::vector<ViewportPtr> viewports;
    return viewports;
}

std::vector<Viewport::Shown>& Viewport::objects() {
    static std::vector<Shown> list;
    return list;
}

Viewport::Viewport(const std::string& name) : name(name), extent(default_extent) {
    if (!isMain()) {
        setOrder(0);
        return;
    }
    setOrder(-1);
    extent = vec2(1, 1);
    slot = 0;
}

ViewportPtr Viewport::Add(const std::string& name) {
    if (name.empty())
        throw std::runtime_error("a viewport needs a name");
    if (all().empty() && name != "main")
        Main();
    if (auto known = Find(name))
        return known;
    return all().emplace_back(NewPrimitive<Viewport>(name));
}

ViewportPtr Viewport::Main() { return Add("main"); }

ViewportPtr Viewport::Find(const std::string& name) {
    for (const auto& v : all())
        if (v->name == name)
            return v;
    return nullptr;
}

ScreenPrimitiveInSlide Viewport::place() {
    return isMain() ? at(vec2(0.5, 0.5), vec2(1, 1)) : at(name);
}

ScreenPrimitiveInSlide Viewport::at(const vec2& center, const vec2& size) {
    auto pis = ScreenPrimitive::at(center);
    pis.second.extent = size;
    return pis;
}

ScreenPrimitiveInSlide Viewport::with(ScreenPrimitiveInSlide placed, const ViewportLook& look) {
    placed.second.look = std::make_shared<const ViewportLook>(look);
    return placed;
}

scalar Viewport::glide(scalar t, const StateInSlide& from, const StateInSlide& to) {
    auto area = [](const StateInSlide& s) {
        const vec2 e = s.getExtent()(0) > 0 ? s.getExtent() : default_extent;
        return e(0) * e(1) * s.getScale() * s.getScale();
    };
    const scalar a = area(from), b = area(to);
    if (std::abs(a - b) < 1e-6)
        return t;
    return std::clamp<scalar>(b < a ? 2 * t : 2 * t - 1, 0, 1);
}

vec2 Viewport::getSize() const {
    return vec2(extent(0) * Canvas::size().x, extent(1) * Canvas::size().y);
}

void Viewport::syncToState(const StateInSlide& sis) {
    ScreenPrimitive::syncToState(sis);
    extent = sis.getExtent();
    if (extent(0) <= 0)
        extent = default_extent;
}

void Viewport::show(const StateInSlide& sis) {
    shown = true;
    center = sis.getPosition();
    size = extent * sis.getScale();
    look = sis.look ? *sis.look : ViewportLook();
    if (isMain()) {
        Canvas::SetScene(center, size);
        placeMain(); // labels that follow the scene are drawn next
    }

    auto* draw = ImGui::GetBackgroundDrawList();
    const ImVec2 lo = Canvas::toScreen(center - 0.5 * size), hi = Canvas::toScreen(center + 0.5 * size);
    const ImVec2 origin = Canvas::origin(), end(origin.x + Canvas::size().x, origin.y + Canvas::size().y);
    draw->PushClipRect(origin, end);
    // polyscope cannot fade a viewport, so the background covers it
    const float alpha = isMain() ? 1 : std::clamp(float(sis.alpha), 0.f, 1.f);
    if (alpha < 1) {
        const auto& b = Canvas::background;
        draw->AddRectFilled(lo, hi, ImColor(b[0], b[1], b[2], 1 - alpha));
    }
    if (look.line) {
        ImColor c = look.line->getImColor();
        c.Value.w *= alpha;
        draw->AddRect(lo, hi, c, 0, 0, float(look.thickness * Canvas::pixelScale()));
    }
    draw->PopClipRect();
}

Viewport::Scope::Scope(Viewport& v) : previous(-1), previous_state(CameraView::current) {
    v.takeSlot();
    CameraView::current = &v.state();
    const int active = polyscope::view::getActiveViewportIndex();
    if (active == v.slot)
        return;
    previous = active;
    polyscope::view::activateViewport(v.slot);
}

Viewport::Scope::~Scope() {
    CameraView::current = previous_state;
    if (previous >= 0)
        polyscope::view::activateViewport(previous);
}

void Viewport::takeSlot() {
    if (slot >= 0)
        return;
    const int count = polyscope::view::getNumViewports();
    for (int i = 1; i < count && slot < 0; i++)
        if (std::none_of(all().begin(), all().end(), [i](const ViewportPtr& v) { return v->slot == i; }))
            slot = i;
    if (slot < 0) {
        if (count >= polyscope::view::maxNumViewports)
            throw std::runtime_error("a slide has at most " + std::to_string(polyscope::view::maxNumViewports - 1) + " viewports");
        polyscope::view::setNumViewports(count + 1);
        slot = count;
    }
    // nothing is left from the viewport that had this slot before
    const auto from_main = polyscope::view::getViewportParameters(0);
    parameters()[slot] = from_main;
    parameters()[slot].midflight = false;
    setRectangle(parameters()[slot], {0, 0, 0, 0});
    fresh = true;
}

void Viewport::releaseSlot() {
    setRectangle(parameters()[slot], {0, 0, 0, 0});
    slot = -1;
}

void Viewport::NewFrame() {
    if (!used())
        return;
    // polyscope activates the viewport under the mouse
    if (polyscope::view::getActiveViewportIndex() != 0)
        polyscope::view::activateViewport(0);
    polyscope::view::setViewportsShareNavigation(false);
    objects().clear();
    // a scene that was moved gets the whole slide back
    if (!Main()->shown)
        placeMain();
    for (auto& v : all())
        v->shown = false;
}

void Viewport::placeMain() {
    const auto r = Canvas::sceneInWindow();
    auto& p = parameters()[0];
    if (std::array<float, 4>{p.viewportRelativePosX, p.viewportRelativePosY, p.viewportRelativeWidth, p.viewportRelativeHeight} == r)
        return;
    setRectangle(p, r);
    polyscope::view::updateViewportDimensions();
}

void Viewport::sortSlots(std::vector<Viewport*> on) {
    std::vector<int> slots;
    for (auto* v : on)
        slots.push_back(v->slot);
    // polyscope draws them in the order of the slots
    std::stable_sort(on.begin(), on.end(), [](auto* a, auto* b) { return a->getDepth() < b->getDepth(); });
    std::sort(slots.begin(), slots.end());
    std::vector<polyscope::view::ViewParameters> saved;
    for (auto* v : on)
        saved.push_back(parameters()[v->slot]);
    for (size_t i = 0; i < on.size(); i++) {
        on[i]->slot = slots[i];
        parameters()[slots[i]] = saved[i];
    }
}

void Viewport::Arrange() {
    if (!used())
        return;
    std::vector<Viewport*> on;
    for (auto& v : all()) {
        if (v->isMain())
            continue;
        if (v->shown) {
            v->takeSlot();
            on.push_back(v.get());
        } else if (v->slot >= 0 && !v->fresh)
            v->releaseSlot();
        v->fresh = false;
    }
    std::sort(on.begin(), on.end(), [](auto* a, auto* b) { return a->slot < b->slot; });
    if (!std::is_sorted(on.begin(), on.end(), [](auto* a, auto* b) { return a->getDepth() < b->getDepth(); }))
        sortSlots(on);

    int last = 0;
    for (auto& v : all())
        last = std::max(last, v->slot);
    if (last + 1 < polyscope::view::getNumViewports())
        polyscope::view::setNumViewports(last + 1);

    for (auto* v : on) {
        auto& p = parameters()[v->slot];
        setRectangle(p, Canvas::inWindow(v->center, v->size));
        p.bgColor = v->look.background ? inverseTonemap(v->look.background->toArray()) : polyscope::view::bgColor;
    }
    polyscope::view::updateViewportDimensions();
    for (auto* v : on)
        if (v->must_frame) {
            Scope in(*v);
            v->getCamera()->enable(v->may_fly);
            CameraView::followPoint();
            v->must_frame = false;
        }
    showObjects();
    shareCameras();
}

void Viewport::Show(polyscope::Structure* s, const std::vector<ViewportPtr>& in, SentVisibility& sent) {
    if (used())
        objects().push_back({s, in, &sent});
}

ViewportPtr Viewport::Showing(polyscope::Structure* s) {
    std::vector<ViewportPtr> in;
    const auto drawn = std::find_if(objects().begin(), objects().end(), [s](const auto& o) { return o.structure == s; });
    if (drawn != objects().end())
        in = drawn->in;
    else if (used())
        // not drawn yet in this frame, so this reads the last one
        for (const auto& v : all())
            if (v->slot >= 0 && s->getViewportVisibility(v->slot))
                in.push_back(v);
    if (in.empty() || std::find(in.begin(), in.end(), Main()) != in.end())
        return Main();
    return in.size() == 1 ? in[0] : nullptr;
}

std::optional<vec2> Viewport::toSlide(const vec& p) {
    if (isMain())
        return WorldToScreen(p);
    if (slot < 0)
        return std::nullopt;
    Scope in(*this);
    // the followed point can be an object that just moved
    CameraView::followPoint(&shared_view);
    glm::mat4 P = polyscope::view::getCameraPerspectiveMatrix();
    // polyscope gets the new rectangle at the end of the frame
    const vec2 pixels(size(0) * Canvas::size().x, size(1) * Canvas::size().y);
    P[0][0] = P[1][1] * float(pixels(1) / pixels(0));
    const vec2 q = Canvas::fromClip(P * polyscope::view::viewMat * glm::vec4(p(0), p(1), p(2), 1));
    return vec2(center + size.cwiseProduct(q - vec2(0.5, 0.5)));
}

void Viewport::showObjects() {
    const int count = polyscope::view::getNumViewports();
    for (auto& [s, in, sent] : objects()) {
        uint64_t shown = 0;
        if (in.empty())
            shown = 1;
        for (const auto& v : in)
            if (v->slot >= 0)
                shown |= uint64_t(1) << v->slot;
        for (int i = 0; i < count; i++) {
            const uint64_t bit = uint64_t(1) << i;
            if (i >= sent->count || (shown & bit) != (sent->shown & bit))
                s->setViewportVisibility(i, shown & bit);
        }
        // the bits after count do not change
        const uint64_t now = count < 64 ? (uint64_t(1) << count) - 1 : ~uint64_t(0);
        sent->shown = (sent->shown & ~now) | (shown & now);
        sent->count = std::max(sent->count, count);
    }
}

ViewportPtr Viewport::Under(const ImVec2& pixel) {
    ViewportPtr top;
    const vec2 p = Canvas::fromScreen(pixel);
    for (const auto& v : all())
        if (!v->isMain() && v->shown && std::abs(p(0) - v->center(0)) < 0.5 * v->size(0) && std::abs(p(1) - v->center(1)) < 0.5 * v->size(1))
            if (!top || v->slot > top->slot)
                top = v;
    return top;
}

Viewport* Viewport::Drawn() {
    const int active = polyscope::view::getActiveViewportIndex();
    for (const auto& v : all())
        if (v->slot == active)
            return v.get();
    return nullptr;
}

void Viewport::setCamera(const CameraViewPtr& view, bool fly, bool keep_turned) {
    if (!view)
        return;
    // a viewport that was not on screen has no camera to keep
    keep_turned = keep_turned && slot >= 0;
    Scope in(*this);
    must_frame = view->isFraming() && !(keep_turned && view->isTurned());
    if (!view->isFraming())
        return CameraView::Show(view, fly, keep_turned);
    may_fly = fly;
    state().view = view;
}

bool Viewport::joinCamera(const CameraViewPtr& view) {
    for (const auto& v : all()) {
        if (v.get() == this || v->getCamera() != view || !v->shown)
            continue;
        takeSlot();
        const auto from = polyscope::view::getViewportParameters(v->slot);
        Scope in(*this);
        polyscope::view::viewMat = shared_view = from.viewMat;
        polyscope::view::fov = from.fov;
        polyscope::view::viewCenter = from.viewCenter;
        polyscope::view::upDir = from.upDir;
        camera_state.landing = v->state().landing;
        camera_state.point = v->state().point;
        camera_state.view = view;
        must_frame = false;
        return true;
    }
    return false;
}

std::string Viewport::Using(const std::string& file, const ViewportPtr& except) {
    std::string names;
    for (const auto& v : all())
        if (v != (except ? except : Main()) && v->shown && v->getCamera() && v->getCamera()->getFile() == file)
            names += (names.empty() ? "" : ", ") + v->name;
    return names;
}

// polyscope can only link all the viewports or none
void Viewport::shareCameras() {
    std::map<CameraView*, std::vector<Viewport*>> users;
    for (auto& v : all())
        if (v->getCamera() && (v->shown || v->isMain()))
            users[v->getCamera().get()].push_back(v.get());
    for (auto& [view, group] : users) {
        if (group.size() < 2)
            continue;
        std::vector<polyscope::view::ViewParameters> now;
        for (auto* v : group)
            now.push_back(polyscope::view::getViewportParameters(v->slot));
        if (std::any_of(now.begin(), now.end(), [](const auto& p) { return p.midflight; }))
            continue;
        size_t moved = 0;
        for (size_t i = 0; i < group.size(); i++)
            if (now[i].viewMat != group[i]->shared_view)
                moved = i;
        for (size_t i = 0; i < group.size(); i++) {
            group[i]->shared_view = now[moved].viewMat;
            if (i == moved)
                continue;
            Scope in(*group[i]);
            polyscope::view::viewMat = now[moved].viewMat;
            polyscope::view::fov = now[moved].fov;
            polyscope::view::viewCenter = now[moved].viewCenter;
        }
    }
}

void Viewport::replayFlights(float seconds) {
    if (!used())
        return CameraView::replayFlight(seconds);
    for (auto& v : all())
        if (v->slot >= 0) {
            Scope in(*v);
            CameraView::replayFlight(seconds);
        }
}

void Viewport::endReplays() {
    if (!used())
        return CameraView::endReplay();
    for (auto& v : all())
        if (v->slot >= 0) {
            Scope in(*v);
            CameraView::endReplay();
        }
}

void Viewport::followPoints() {
    if (!used())
        return CameraView::followPoint();
    for (auto& v : all())
        if (v->slot >= 0 && v->state().point) {
            Scope in(*v);
            // shared_view moves too, so this does not count as a turn with the mouse
            CameraView::followPoint(&v->shared_view);
        }
}

PrimitiveInSlide In(const std::vector<ViewportPtr>& viewports, PrimitiveInSlide object) {
    if (!object.first->isPolyscopePrimitive())
        throw std::runtime_error("only objects of the 3D scene can be placed in a viewport");
    object.second.viewports = viewports;
    return object;
}

} // namespace slope
