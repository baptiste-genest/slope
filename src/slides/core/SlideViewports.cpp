#include "slides/core/SlideViewports.h"
#include "content/polyscope_primitives/PolyscopePrimitive.h"
#include <spdlog/spdlog.h>
#include <algorithm>

namespace slope {

static bool contains(const std::vector<ViewportPtr>& list, const ViewportPtr& v) {
    return std::find(list.begin(), list.end(), v) != list.end();
}

static bool isEmpty(const Slide& slide, const ViewportPtr& v) {
    return std::none_of(slide.begin(), slide.end(), [&](const auto& pis) { return contains(pis.second.viewports, v); });
}

static void removeEmpty(Slide& slide, const std::vector<ViewportPtr>& viewports) {
    for (const auto& v : viewports)
        if (!v->isMain() && slide.contains(v) && !slide.named_viewports.count(v) && isEmpty(slide, v)) {
            slide.remove(v);
            slide.cameras.erase(v);
        }
}

void SlideViewports::placed(Slide& slide, const PrimitivePtr& ptr, const std::vector<ViewportPtr>& before) {
    if (auto v = std::dynamic_pointer_cast<Viewport>(ptr)) {
        slide.named_viewports.insert(v);
        return;
    }
    for (const auto& v : slide.at(ptr).viewports)
        if (!v->isMain() && !slide.contains(v))
            slide.add(v, v->place().second);
    removeEmpty(slide, before);
}

void SlideViewports::remove(Slide& slide, const PrimitivePtr& ptr) {
    auto it = slide.find(ptr);
    if (it == slide.end())
        return;
    if (auto v = std::dynamic_pointer_cast<Viewport>(ptr)) {
        if (v->isMain())
            throw std::runtime_error("the viewport \"main\" is the full scene and cannot be removed. "
                                     "Place it without a label to give it the whole slide");
        std::vector<PrimitivePtr> only_there;
        for (auto& [p, sis] : slide)
            if (contains(sis.viewports, v)) {
                std::erase(sis.viewports, v);
                if (sis.viewports.empty())
                    only_there.push_back(p);
            }
        for (const auto& p : only_there)
            slide.remove(p);
        slide.remove(v);
        slide.named_viewports.erase(v);
        slide.cameras.erase(v);
        return;
    }
    const auto viewports = it->second.viewports;
    slide.remove(ptr);
    removeEmpty(slide, viewports);
}

// Frames the objects of the viewport at their place on this slide. The camera of a close-up is 3 times closer.
static CameraView::Framing framing(const Slide& slide, const ViewportPtr& v, bool close_up) {
    std::vector<std::pair<PolyscopePrimitivePtr, StateInSlide>> objects;
    for (const auto& [p, sis] : slide)
        if (contains(sis.viewports, v))
            if (auto object = std::dynamic_pointer_cast<PolyscopePrimitive>(p))
                objects.emplace_back(object, sis);
    const StateInSlide place = slide.at(v);
    return [v, objects, place, close_up](glm::vec3& from, glm::vec3& to) {
        glm::vec3 lo(INFINITY), hi(-INFINITY);
        for (const auto& [object, sis] : objects)
            object->growBox(sis, lo, hi);
        if (!(lo.x <= hi.x))
            lo = glm::vec3(-1), hi = glm::vec3(1);
        v->syncToState(place);
        const vec2 size = v->getSize();
        CameraView::fit(lo, hi, polyscope::view::defaultFov, float(size(0) / size(1)), from, to);
        if (close_up)
            from = to + (from - to) / 3.f;
    };
}

void SlideViewports::complete(std::vector<Slide>& slides) {
    if (!Viewport::used())
        return;
    const auto main = Viewport::Main();
    // on every slide, the scene glides from one place to the next
    if (std::any_of(slides.begin(), slides.end(), [&](const Slide& s) { return s.contains(main); }))
        for (auto& s : slides)
            if (!s.contains(main))
                s.add(main, main->place().second);

    std::set<ViewportPtr> warned;
    std::set<CameraViewPtr> framed;
    for (size_t i = 0; i < slides.size(); i++) {
        Slide& s = slides[i];
        for (auto it = s.cameras.begin(); it != s.cameras.end();) {
            if (s.contains(it->first)) {
                // a camera of the deck without a saved view
                if (it->second->isFraming() && framed.insert(it->second).second)
                    it->second->setFraming(framing(s, it->first, it->second->isFollowing()));
                ++it;
                continue;
            }
            if (warned.insert(it->first).second)
                spdlog::warn("slide {} gives a camera to the viewport \"{}\", but nothing is in it", i, it->first->getName());
            it = s.cameras.erase(it);
        }
        for (const auto& [p, sis] : s) {
            auto v = std::dynamic_pointer_cast<Viewport>(p);
            if (!v || v->isMain() || s.cameras.count(v))
                continue;
            // a viewport keeps its camera while it stays
            s.cameras[v] = i > 0 && slides[i - 1].contains(v) ? slides[i - 1].cameras.at(v) : CameraView::Frame(v->getName(), framing(s, v, false));
        }
    }
}

} // namespace slope
