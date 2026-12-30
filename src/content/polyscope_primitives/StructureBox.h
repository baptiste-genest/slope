#ifndef STRUCTUREBOX_H
#define STRUCTUREBOX_H

#include <cstdint>
#include <glm/glm.hpp>

namespace polyscope {
class Structure;
}

namespace slope {

// Grows a box so that it contains a structure placed with this transform, at the current position of its points.
// With a limit, it skips points of a large structure, which is faster but less exact.
void growBox(polyscope::Structure* s, const glm::mat4& T, glm::vec3& lo, glm::vec3& hi, size_t limit = SIZE_MAX);

} // namespace slope

#endif // STRUCTUREBOX_H
