#ifndef SHADOWFIT_H
#define SHADOWFIT_H

#include <glm/glm.hpp>
#include <optional>
#include <vector>

namespace slope {

// Computes the regions seen by the light and the automatic settings from the bounding boxes of the objects.
namespace shadow_fit {

// Bounding box of an object that casts a shadow.
struct Caster {
    glm::vec3 lo, hi;
    // From 0 to 1. It increases while the object fades in, to avoid jumps during a transition.
    float weight = 1;
    // True for a mesh, which can be used as the ground.
    bool surface = false;

    glm::vec3 center() const { return 0.5f * (lo + hi); }
    float radius() const { return 0.5f * glm::length(hi - lo); }
};

// Square region seen by the light, given by its center and half its side.
struct Region {
    glm::vec3 center;
    float radius;
    // Extent of the scene in front of and behind the center, along the light.
    float front = 0, back = 0;
};

// Bounding box of all the casters.
Caster around(const std::vector<Caster>& casters);

// Radius of the largest object. A flat ground and isolated points are ignored.
float size(const std::vector<Caster>& casters);

// Floor under the lowest object. Its weight is 0 when this object is already a ground.
struct Floor {
    float height = 0, share = 1;
};
Floor floorUnder(const std::vector<Caster>& casters, const glm::vec3& up);

// Axes of the map, orthogonal to the light.
void lightAxes(const glm::vec3& to_light, glm::vec3& t1, glm::vec3& t2);

// Regions covered by the maps, sorted from the closest to the camera. A deep scene has two.
// The region is the whole scene unless the camera sees a much smaller part of it.
// `before` contains the regions of the last frame. Their sizes are reused when possible.
// `floor` is the height of the floor along `up`. `margin` is added around the visible part.
std::vector<Region> regions(const std::vector<Caster>& casters, const glm::vec3& to_light, const glm::mat4& camera,
                            const glm::vec3& up, std::optional<float> floor, float margin,
                            const std::vector<Region>& before = {});

} // namespace shadow_fit
} // namespace slope

#endif // SHADOWFIT_H
