#include "slides/core/Slide.h"

void slope::Slide::add(PrimitivePtr p, const StateInSlide& sis) {
    add(p, sis, -1);
}

void slope::Slide::add(PrimitivePtr p, const StateInSlide& sis, int forced_order) {
    if (p->isScreenSpace())
        if (p->isExclusive()) {
            if (title_primitive != nullptr) {
                this->erase(title_primitive);
                insertion_order.erase(title_primitive);
            }
            title_primitive = std::static_pointer_cast<TextualPrimitive>(p);
        }
    bool already_present = this->contains(p);
    if (!already_present)
        insertion_order[p] = forced_order >= 0 ? forced_order : insertion_counter++;
    StateInSlide old_sis;
    if (already_present)
        old_sis = (*this)[p];
    (*this)[p] = sis;
    if (already_present) {
        if (old_sis.updaterOverrided && !sis.updaterOverrided) {
            (*this)[p].updaterOverrided = true;
            (*this)[p].updaterOverride = old_sis.updaterOverride;
        }
    }
}

void slope::Slide::add(PrimitivePtr p, const vec2& pos) {
    add(p, StateInSlide(pos));
}

std::vector<slope::PrimitiveInSlide> slope::Slide::getDepthSorted() const {
    std::vector<PrimitiveInSlide> rslt;
    for (const auto& pis : *this) {
        rslt.push_back(pis);
    }
    std::sort(rslt.begin(), rslt.end(), [this](const PrimitiveInSlide& a, const PrimitiveInSlide& b) {
        if (a.first->getDepth() != b.first->getDepth())
            return a.first->getDepth() < b.first->getDepth();
        return orderOf(a.first) < orderOf(b.first);
    });
    return rslt;
}

int slope::Slide::orderOf(const PrimitivePtr& p) const {
    auto it = insertion_order.find(p);
    return it == insertion_order.end() ? -1 : it->second;
}

void slope::Slide::add(PrimitiveInSlide pis) {
    add(pis.first, pis.second);
}

void slope::Slide::remove(PrimitivePtr ptr) {
    this->erase(ptr);
    insertion_order.erase(ptr);
}

std::map<slope::ScreenPrimitivePtr, slope::StateInSlide> slope::Slide::getScreenPrimitives() const {
    std::map<ScreenPrimitivePtr, StateInSlide> rslt;
    for (auto&& [ptr, sis] : *this) {
        if (!ptr->isScreenSpace())
            continue;
        rslt[std::dynamic_pointer_cast<ScreenPrimitive>(ptr)] = sis;
    }
    return rslt;
}

std::map<slope::PolyscopePrimitivePtr, slope::StateInSlide> slope::Slide::getPolyscopePrimitives() const {
    std::map<PolyscopePrimitivePtr, StateInSlide> rslt;
    for (auto& pis : *this) {
        if (!pis.first)
            continue;
        if (pis.first->isPolyscopePrimitive())
            rslt[std::dynamic_pointer_cast<PolyscopePrimitive>(pis.first)] = pis.second;
    }
    return rslt;
}

std::string slope::Slide::getTitle() const {
    if (title_primitive == nullptr)
        return "";
    return title_primitive->content;
}

// Moves the camera of the full scene.
static void moveScene(const slope::CameraViewPtr& view, bool fly, bool keep_turned) {
    if (slope::Viewport::used())
        slope::Viewport::Main()->setCamera(view, fly, keep_turned);
    else
        slope::CameraView::Show(view, fly, keep_turned);
}

void slope::Slide::setCam(bool fly, bool keep_turned) const {
    if (camera)
        moveScene(camera, fly, keep_turned);
    for (const auto& [v, view] : cameras)
        v->setCamera(view, fly, keep_turned);
}

void slope::Slide::setCamAfter(const Slide& previous) const {
    if (camera && !sameCamera(previous))
        moveScene(camera, true, false);
    for (const auto& [v, view] : cameras) {
        const auto before = previous.cameras.find(v);
        if (before == previous.cameras.end()) {
            // a new viewport has no view to fly from
            if (!v->joinCamera(view))
                v->setCamera(view, false);
        } else if (before->second != view)
            v->setCamera(view, true);
    }
}

bool slope::Slide::sameCamera(const Slide& other) const {
    if (camera && !other.camera)
        return false;
    if (!camera && other.camera)
        return false;
    if (!camera && !other.camera)
        return true;
    return camera == other.camera;
}
