#include "content/polyscope_primitives/ShadowFit.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace slope::shadow_fit {

namespace {

using Polygon = std::vector<glm::vec3>;
// Half space of the points p such that dot(xyz, p) + w >= 0.
using Plane = glm::vec4;

float side(const Plane& P, const glm::vec3& p) { return glm::dot(glm::vec3(P), p) + P.w; }

Polygon clip(Polygon poly, const std::vector<Plane>& planes) {
    for (const Plane& P : planes) {
        Polygon kept;
        for (size_t i = 0; i < poly.size(); i++) {
            const glm::vec3 a = poly[i], b = poly[(i + 1) % poly.size()];
            const float da = side(P, a), db = side(P, b);
            if (da >= 0)
                kept.push_back(a);
            if ((da >= 0) != (db >= 0))
                kept.push_back(a + da / (da - db) * (b - a));
        }
        poly = std::move(kept);
    }
    return poly;
}

// Faces of a cube. The bits of a corner index are its x, y and z.
std::vector<Polygon> faces(const std::array<glm::vec3, 8>& c) {
    std::vector<Polygon> out;
    for (const auto& f : {std::array{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}})
        out.push_back({c[f[0]], c[f[1]], c[f[2]], c[f[3]]});
    return out;
}

std::array<glm::vec3, 8> corners(const Caster& b) {
    std::array<glm::vec3, 8> c;
    for (int i = 0; i < 8; i++)
        c[i] = {i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y, i & 4 ? b.hi.z : b.lo.z};
    return c;
}

std::vector<Plane> planesOf(const Caster& b) {
    return {{1, 0, 0, -b.lo.x}, {0, 1, 0, -b.lo.y}, {0, 0, 1, -b.lo.z},
            {-1, 0, 0, b.hi.x}, {0, -1, 0, b.hi.y}, {0, 0, -1, b.hi.z}};
}

// Size of a box along a direction.
float extent(const Caster& c, const glm::vec3& d) { return glm::dot(glm::abs(d), c.hi - c.lo); }

// 0 for a flat box, 1 for a solid one.
float solidity(const Caster& c) {
    const glm::vec3 d = c.hi - c.lo;
    return glm::smoothstep(0.03f, 0.1f, std::min({d.x, d.y, d.z}) / std::max({d.x, d.y, d.z, 1e-20f}));
}

// Square that contains the points, seen from the light.
struct Square {
    glm::vec2 lo = glm::vec2(INFINITY), hi = glm::vec2(-INFINITY);
    bool empty() const { return !(lo.x <= hi.x); }
    float radius() const { return 0.5f * std::max(hi.x - lo.x, hi.y - lo.y); }
};

} // namespace

Caster around(const std::vector<Caster>& casters) {
    Caster all{glm::vec3(INFINITY), glm::vec3(-INFINITY)};
    for (const Caster& c : casters) {
        all.lo = glm::min(all.lo, c.lo);
        all.hi = glm::max(all.hi, c.hi);
    }
    return all;
}

float size(const std::vector<Caster>& casters) {
    float solid = 0, any = 0;
    for (const Caster& c : casters) {
        any = std::max(any, c.weight * c.radius());
        solid = std::max(solid, solidity(c) * c.weight * c.radius());
    }
    return solid > 0 ? solid : any;
}

Floor floorUnder(const std::vector<Caster>& casters, const glm::vec3& up) {
    auto low = [&](const Caster& c) { return glm::dot(up, c.center()) - 0.5f * extent(c, up); };
    std::vector<Caster> down = casters;
    std::sort(down.begin(), down.end(), [&](auto& a, auto& b) { return low(a) > low(b); });
    Floor f;
    bool first = true;
    for (const Caster& c : down) {
        f.height = first ? low(c) : glm::mix(f.height, low(c), c.weight);
        first = false;
    }
    if (down.size() > 1) {
        const Caster& last = down.back();
        const bool widest = std::all_of(down.begin(), down.end(), [&](auto& c) { return c.radius() <= last.radius(); });
        if (last.surface && widest && extent(last, up) < 0.1f * last.radius())
            f.share = 1 - last.weight;
    }
    // slightly lower, to avoid z-fighting with a face at the same height
    f.height -= 1e-3f * size(casters);
    return f;
}

void lightAxes(const glm::vec3& l, glm::vec3& t1, glm::vec3& t2) {
    t1 = glm::normalize(glm::cross(std::abs(l.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), l));
    t2 = glm::cross(l, t1);
}

std::vector<Region> regions(const std::vector<Caster>& casters, const glm::vec3& l, const glm::mat4& camera,
                            const glm::vec3& up, std::optional<float> floor, float margin,
                            const std::vector<Region>& before) {
    const Caster all = around(casters);
    const Region whole{all.center(), 1.1f * all.radius()};

    const glm::mat4 rows = glm::transpose(camera);
    std::vector<Plane> frustum;
    for (int i = 0; i < 3; i++)
        for (float s : {1.f, -1.f}) {
            const Plane P = rows[3] + s * rows[i];
            frustum.push_back(P / glm::length(glm::vec3(P)));
        }
    std::array<glm::vec3, 8> eye;
    const glm::dmat4 inverse = glm::inverse(glm::dmat4(camera));
    for (int i = 0; i < 8; i++) {
        const glm::dvec4 p = inverse * glm::dvec4(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1, 1);
        eye[i] = glm::vec3(glm::dvec3(p) / p.w);
    }

    // shadows are visible on the objects and on the shaded part of the floor
    std::vector<Polygon> seen;
    auto add = [&](Polygon p) {
        if (!p.empty())
            seen.push_back(std::move(p));
    };
    const float rise = glm::dot(l, up);
    for (const Caster& c : casters) {
        for (auto& f : faces(corners(c))) {
            add(clip(f, frustum));
            if (!floor || rise < 0.02f)
                continue;
            for (auto& p : f)
                p -= (glm::dot(p, up) - *floor) / rise * l;
            add(clip(f, frustum));
        }
        for (auto& f : faces(eye))
            add(clip(f, planesOf(c)));
    }

    glm::vec3 t1, t2;
    lightAxes(l, t1, t2);
    auto square = [&](const std::vector<Plane>& cut) {
        Square s;
        for (const auto& poly : seen)
            for (const auto& p : cut.empty() ? poly : clip(poly, cut)) {
                const glm::vec2 q(glm::dot(p, t1), glm::dot(p, t2));
                s.lo = glm::min(s.lo, q);
                s.hi = glm::max(s.hi, q);
            }
        return s;
    };
    // round the size and the center, so that the map does not change when the camera moves a little
    auto region = [&](const Square& s) {
        const float needed = 1.15f * s.radius() + margin;
        float r = std::exp2(0.5f * std::ceil(2 * std::log2(needed)));
        for (const Region& b : before)
            if (b.radius >= needed && b.radius < 2 * needed)
                r = b.radius;
        const float step = r / 16;
        const glm::vec2 c = glm::round(0.5f * (s.lo + s.hi) / step) * step;
        const glm::vec3& w = whole.center;
        return Region{w + (c.x - glm::dot(w, t1)) * t1 + (c.y - glm::dot(w, t2)) * t2, r};
    };

    // use the smallest depth range that contains the region, for the precision of the maps
    auto fitted = [&](Region r) {
        const float x = glm::dot(r.center, t1), y = glm::dot(r.center, t2), side = 1.2f * r.radius;
        const std::vector<Plane> column = {{t1, side - x}, {-t1, side + x}, {t2, side - y}, {-t2, side + y}};
        float lo = INFINITY, hi = -INFINITY;
        for (const Caster& c : casters)
            for (auto& f : faces(corners(c)))
                for (const auto& p : clip(f, column)) {
                    lo = std::min(lo, glm::dot(p, l));
                    hi = std::max(hi, glm::dot(p, l));
                }
        const float middle = glm::dot(whole.center, l), some = 0.1f * r.radius + 0.02f * whole.radius;
        if (!(lo <= hi))
            lo = hi = middle;
        r.front = hi - middle + some;
        r.back = middle - lo + some;
        return r;
    };

    const Square visible = square({});
    if (visible.empty())
        return {fitted(whole)};
    Region outer = region(visible);
    if (2 * outer.radius > whole.radius)
        outer = whole;

    // the last row gives the distance to the camera, which is constant in orthographic projection
    const Plane away = rows[3];
    if (glm::length(glm::vec3(away)) < 1e-6f)
        return {fitted(outer)};
    float near = INFINITY, far = 0;
    for (const auto& poly : seen)
        for (const auto& p : poly) {
            near = std::min(near, side(away, p));
            far = std::max(far, side(away, p));
        }
    if (far < 4 * near)
        return {fitted(outer)};
    const float split = 0.5f * (std::sqrt(near * far) + 0.25f * (near + far));
    const Square front = square({{-glm::vec3(away), split - away.w}});
    if (front.empty())
        return {fitted(outer)};
    const Region inner = region(front);
    if (2 * inner.radius > outer.radius)
        return {fitted(outer)};
    return {fitted(inner), fitted(outer)};
}

} // namespace slope::shadow_fit
