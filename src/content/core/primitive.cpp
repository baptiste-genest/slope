#include "content/core/primitive.h"

// the Eigen slope is built with, see libslope.h
extern "C" const int SLOPE_EIGEN_ABI_SYMBOL = 0;

std::vector<slope::PrimitivePtr> slope::Primitive::primitives;

slope::TimeObject slope::TimeObject::operator()(Primitive* p) const {
    auto tmp = *this;
    tmp.inner_time = p->getInnerTime();
    tmp.relative_frame_number = p->relativeSlideIndex(tmp.absolute_frame_number);
    // delta_time belongs to the frame, not the primitive, and is stamped once
    // per frame by the slideshow
    return tmp;
}

slope::TransitionAnimator slope::Primitive::DefaultTransition;

void slope::Primitive::addPrimitive(PrimitivePtr ptr) {
    ptr->pid = primitives.size();

    ptr->initPolyscope();
    ptr->transition = Primitive::DefaultTransition;

    // depth stays 0 by default, draw order then follows insertion order

    primitives.push_back(ptr);
}

slope::PrimitivePtr slope::Primitive::get(PrimitiveID id) {
    return primitives[id];
}

slope::index slope::Primitive::relativeSlideIndex(index in) {
    return in - first_slide_to_appear;
}

void slope::Primitive::handleInnerTime() {
    inner_time = ShowClock::now();
}

void slope::Primitive::play(const TimeObject& t, const StateInSlide& sis) {
    enable();
    auto it = t(this);
    draw(it, sis);
    if (sis.updaterOverrided)
        sis.updaterOverride(it);
    else
        updater(it);
}

void slope::Primitive::intro(const TimeObject& t, const StateInSlide& sis) {
    enable();
    auto it = t(this);
    it.transition_parameter = transition.shapeIn(it.transition_parameter);
    playIntro(it, transition.intro(it, sis));
    if (sis.updaterOverrided)
        sis.updaterOverride(it);
    else
        updater(it);
}

void slope::Primitive::outro(const TimeObject& t, const StateInSlide& sis) {
    auto it = t(this);
    it.transition_parameter = transition.shapeOut(it.transition_parameter);
    playOutro(it, transition.outro(it, sis));
    if (sis.updaterOverrided)
        sis.updaterOverride(it);
    else
        updater(it);
}

bool slope::Primitive::isEnabled() const { return enabled; }

void slope::Primitive::disable() {
    if (!enabled)
        return;
    enabled = false;
    forceDisable();
}

void slope::Primitive::enable() {
    if (enabled)
        return;
    enabled = true;
    forceEnable();
    handleInnerTime();
}

slope::TimeTypeSec slope::Primitive::getInnerTime() {
    return ShowClock::since(inner_time);
}

bool slope::Primitive::isExclusive() const {
    return exclusive;
}

void slope::Primitive::initPolyscope() {}

void slope::Primitive::setDepth(int d) { depth = d; }

int slope::Primitive::getDepth() const { return depth; }

void slope::Primitive::upFirstSlideNumber(int f) {
    first_slide_to_appear = std::min(first_slide_to_appear, f);
}

slope::OverrideUpdater slope::Primitive::setUpdater(const Updater& up) {
    return {pid, up};
}

void slope::Primitive::forceDisable() {}

void slope::Primitive::forceEnable() {}
