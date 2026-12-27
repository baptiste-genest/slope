#ifndef SLIDEVIEWPORTS_H
#define SLIDEVIEWPORTS_H

#include "slides/core/Slide.h"

namespace slope {

// Keeps the viewports of a slide in agreement with its objects.
namespace SlideViewports {

// Call after ptr was added to the slide. `before` is the list of viewports it had there.
// Adds the viewports of the object, and removes those it left empty.
void placed(Slide& slide, const PrimitivePtr& ptr, const std::vector<ViewportPtr>& before);
// Removes a primitive. A viewport leaves with the objects that are only in it, and an object with the viewports it left empty.
void remove(Slide& slide, const PrimitivePtr& ptr);
// Gives every slide a place for the full scene and a camera for each viewport, once all the slides are built.
void complete(std::vector<Slide>& slides);

} // namespace SlideViewports

} // namespace slope

#endif // SLIDEVIEWPORTS_H
