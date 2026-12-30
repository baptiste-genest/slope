#include "content/polyscope_primitives/StructureBox.h"
#include "polyscope/curve_network.h"
#include "polyscope/point_cloud.h"
#include "polyscope/surface_mesh.h"

void slope::growBox(polyscope::Structure* s, const glm::mat4& T, glm::vec3& lo, glm::vec3& hi, size_t limit) {
    // spheres and tubes are wider than their points
    auto read = [&](polyscope::render::ManagedBuffer<glm::vec3>& buffer, float radius) {
        buffer.ensureHostBufferPopulated();
        const glm::vec3* points = buffer.begin();
        const size_t count = buffer.end() - points, stride = 1 + count / limit;
        for (size_t i = 0; i < count; i += stride) {
            const glm::vec3 p(T * glm::vec4(points[i], 1));
            lo = glm::min(lo, p - radius);
            hi = glm::max(hi, p + radius);
        }
    };
    // the box of polyscope is only computed at registration, so a moving point needs its current position
    if (auto* m = dynamic_cast<polyscope::SurfaceMesh*>(s))
        read(m->vertexPositions, 0);
    else if (auto* p = dynamic_cast<polyscope::PointCloud*>(s))
        read(p->points, float(p->getPointRadius()));
    else if (auto* c = dynamic_cast<polyscope::CurveNetwork*>(s))
        read(c->nodePositions, c->getRadius());
    else {
        const auto [a, b] = s->boundingBox();
        lo = glm::min(lo, a);
        hi = glm::max(hi, b);
    }
}
