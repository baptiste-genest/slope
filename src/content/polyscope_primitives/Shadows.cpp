#include "content/polyscope_primitives/Shadows.h"
#include "content/authoring/Params.h"
#include "content/polyscope_primitives/CameraView.h"
#include "content/polyscope_primitives/SceneBuffers.h"
#include "content/polyscope_primitives/ShadowFit.h"
#include "content/polyscope_primitives/Viewport.h"
#include "content/screen_primitives/layout/Canvas.h"
#include "math/easing.h"

#include "polyscope/context.h"
#include "polyscope/curve_network.h"
#include "polyscope/internal.h"
#include "polyscope/point_cloud.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/opengl/gl_engine.h"
#include "polyscope/render/opengl/shaders/texture_draw_shaders.h"
#include "polyscope/surface_mesh.h"
#include "polyscope/view.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <map>
#include <spdlog/spdlog.h>

namespace slope {

namespace ps = polyscope;

namespace {

namespace gfx = polyscope::render;
using gfx::backend_openGL3::GLEngine;

// Darkens the points hidden from the light. It only uses the depth buffer, so it works for every structure.
const gfx::ShaderStageSpecification kShadowFrag = {
    gfx::ShaderStageType::Fragment,
    {
        {"u_viewProj", ps::RenderDataType::Matrix44Float},
        {"u_invViewProj", ps::RenderDataType::Matrix44Float},
        {"u_lightViewProj", ps::RenderDataType::Matrix44Float},
        {"u_lightViewProjWide", ps::RenderDataType::Matrix44Float},
        {"u_toLight", ps::RenderDataType::Vector3Float},
        {"u_toLightInView", ps::RenderDataType::Vector3Float},
        {"u_up", ps::RenderDataType::Vector3Float},
        {"u_darkness", ps::RenderDataType::Float},
        {"u_softness", ps::RenderDataType::Vector2Float},
        {"u_bias", ps::RenderDataType::Vector2Float},
        {"u_contact", ps::RenderDataType::Vector2Float},
        {"u_depth", ps::RenderDataType::Vector2Float},
        {"u_reach", ps::RenderDataType::Vector2Float},
        {"u_regions", ps::RenderDataType::Int},
        {"u_columns", ps::RenderDataType::Int},
        {"u_hasFaded", ps::RenderDataType::Int},
        {"u_floor", ps::RenderDataType::Float},
        {"u_pass", ps::RenderDataType::Int},
        {"u_samples", ps::RenderDataType::Float},
        {"u_invProj", ps::RenderDataType::Matrix44Float},
        {"u_peeled", ps::RenderDataType::Int},
    },
    {},
    {
        {"t_depth", ps::ShaderTextureType::Texture2D},
        {"t_minDepth", ps::ShaderTextureType::Texture2D},
        {"t_normal", ps::ShaderTextureType::Texture2D},
        {"t_floor", ps::ShaderTextureType::Texture2D},
        {"t_mask", ps::ShaderTextureType::Texture2D},
        {"t_opaqueDepth", ps::ShaderTextureType::Texture2D},
        {"t_opaqueColor", ps::ShaderTextureType::Texture2D},
        {"t_fadedDepth", ps::ShaderTextureType::Texture2D},
        {"t_fadedColor", ps::ShaderTextureType::Texture2D},
    },
    R"(
      ${ GLSL_VERSION }$
      in vec2 tCoord;
      uniform mat4 u_viewProj;
      uniform mat4 u_invViewProj;
      uniform mat4 u_lightViewProj;
      uniform mat4 u_lightViewProjWide;
      uniform vec3 u_toLight;
      uniform vec3 u_toLightInView;
      uniform vec3 u_up;
      uniform float u_darkness;
      // one value for the close region and one for the wide region, which are side by side in the maps
      uniform vec2 u_softness;
      uniform vec2 u_bias;
      uniform vec2 u_depth;
      uniform vec2 u_reach;
      uniform int u_regions;
      uniform int u_columns;
      uniform vec2 u_contact; // smallest and largest
      uniform int u_hasFaded;
      uniform float u_floor;
      uniform mat4 u_invProj;
      uniform int u_pass; // 0 to draw the surfaces, 1 to prepare the floor, 2 to draw it, 3 to prepare the surfaces
      uniform float u_samples;
      uniform int u_peeled;
      uniform sampler2D t_depth;
      uniform sampler2D t_minDepth;
      uniform sampler2D t_normal;
      uniform sampler2D t_floor;
      uniform sampler2D t_mask;
      uniform sampler2D t_opaqueDepth;
      uniform sampler2D t_opaqueColor;
      uniform sampler2D t_fadedDepth;
      uniform sampler2D t_fadedColor;
      layout(location = 0) out vec4 outputF;

      vec3 worldAt(vec2 uv, float depth) {
        vec4 p = u_invViewProj * vec4(2.0 * vec3(uv, depth) - vec3(1.0), 1.0);
        return p.xyz / p.w;
      }

      // part of the light blocked before p, averaged over a disc that faces the light
      // the shadow increases over the depth `contact`, which gives a smooth shade on round objects
      float occlusion(vec3 p, float slope, float contact) {
        vec3 t1 = normalize(cross(u_toLight, abs(u_toLight.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
        vec3 t2 = cross(u_toLight, t1);
        // each pixel of a 4 by 4 tile uses different samples, and the final pass averages them
        float cell = mod(floor(gl_FragCoord.x), 4.0) + 4.0 * mod(floor(gl_FragCoord.y), 4.0);
        float turn = 6.2831853 * (cell + 0.5) / 16.0;
        float grain = fract(0.618034 * cell + 0.5);
        vec2 stopped = vec2(0.0, 0.0);
        vec4 center = u_lightViewProj * vec4(p, 1.0);
        int region = 0;
        mat4 toMap = u_lightViewProj;
        if (u_regions == 2 && max(abs(center.x), abs(center.y)) / center.w + u_reach.x > mix(0.85, 1.0, grain)) {
          region = 1;
          toMap = u_lightViewProjWide;
          center = toMap * vec4(p, 1.0);
        }
        // early exit far from the shadows, which is the case for most of the floor
        if (max(abs(center.x), abs(center.y)) > center.w * (1.0 + u_reach[region])) return 0.0;
        float softness = u_softness[region];
        contact /= u_depth[region];
        float count = u_samples;
        for (float i = 0.0; i < count; i += 1.0) {
          float angle = 2.3999632 * i + turn;
          float ring = sqrt((i + grain) / count);
          vec3 off = softness * ring * (cos(angle) * t1 + sin(angle) * t2);
          // avoids self shadowing on tilted surfaces. Using the normal here would make the triangles visible
          off += (u_bias[region] + slope * softness * ring) * u_toLight;
          vec4 q = toMap * vec4(p + off, 1.0);
          vec3 s = 0.5 * q.xyz / q.w + vec3(0.5);
          if (s.x < 0.0 || s.x > 1.0 || s.y < 0.0 || s.y > 1.0) continue;
          s.x = (min(s.x, 0.99999) + float(region)) / float(u_columns);
          float gap = s.z - texture(t_opaqueDepth, s.xy).r;
          if (gap > 0.0) stopped.x += texture(t_opaqueColor, s.xy).a * min(gap / contact, 1.0);
          if (u_hasFaded == 0) continue;
          gap = s.z - texture(t_fadedDepth, s.xy).r;
          if (gap > 0.0) stopped.y += texture(t_fadedColor, s.xy).a * min(gap / contact, 1.0);
        }
        stopped /= count;
        return 1.0 - (1.0 - stopped.x) * (1.0 - stopped.y);
      }

      vec3 viewAt(ivec2 pixel, float depth) {
        vec4 p = u_invProj * vec4(2.0 * vec3((vec2(pixel) + 0.5) / vec2(textureSize(t_depth, 0)), depth) - vec3(1.0), 1.0);
        return p.xyz / p.w;
      }

      // average of the 4 by 4 neighbor pixels that are on the same surface
      float smoothMask(float depth, vec3 n) {
        ivec2 pixel = ivec2(gl_FragCoord.xy);
        ivec2 last = textureSize(t_depth, 0) - ivec2(1);
        vec3 p = viewAt(pixel, depth);
        float apart = 2.0 * length(viewAt(pixel + ivec2(1, 0), depth) - p);
        float sum = 0.0, total = 0.0;
        for (int y = -2; y < 2; y++)
          for (int x = -2; x < 2; x++) {
            ivec2 q = clamp(pixel + ivec2(x, y), ivec2(0), last);
            float w = max(0.0, 1.0 - abs(dot(viewAt(q, texelFetch(t_depth, q, 0).r) - p, n)) / apart);
            sum += w * texelFetch(t_mask, q, 0).r;
            total += w;
          }
        return total > 0.0 ? sum / total : texelFetch(t_mask, pixel, 0).r;
      }

      vec3 normalAt(ivec2 pixel) {
        vec4 drawn = texelFetch(t_normal, pixel, 0);
        return 2.0 * drawn.rgb / max(drawn.a, 1e-3) - vec3(1.0);
      }

      // variation of the normal per unit of length. It is 0 on the triangles of a flat shaded mesh
      float bend(float depth, vec3 n) {
        ivec2 pixel = ivec2(gl_FragCoord.xy);
        ivec2 last = textureSize(t_depth, 0) - ivec2(1);
        vec3 p = viewAt(pixel, depth);
        float most = 0.0;
        for (int axis = 0; axis < 2; axis++) {
          float least = 1e6; // minimum of both sides, because one of them can cross an edge
          for (int side = -1; side < 2; side += 2) {
            ivec2 half_step = 6 * side * (axis == 0 ? ivec2(1, 0) : ivec2(0, 1));
            ivec2 q = clamp(pixel + 2 * half_step, ivec2(0), last);
            vec3 d = viewAt(q, texelFetch(t_depth, q, 0).r) - p;
            float away = max(length(d), 1e-9);
            if (abs(dot(d, n)) > 0.5 * away) continue; // another object
            vec3 there = normalAt(q);
            vec3 between = normalAt(clamp(pixel + half_step, ivec2(0), last));
            // the normal turns progressively on a smooth surface, and jumps at an edge or at another object
            if (length(2.0 * between - n - there) > 0.5 * length(there - n) + 0.01) continue;
            least = min(least, max(length(there - n) - 0.002, 0.0) / away);
          }
          if (least < 1e6) most = max(most, least);
        }
        return most;
      }

      void main() {
        float depth = texture(t_depth, tCoord).r;
        float dark = 0.0;
        if (u_pass == 1 || u_pass == 2) {
          vec3 a = worldAt(tCoord, 0.0);
          vec3 b = worldAt(tCoord, 0.5); // 0.5 because the far plane is too far for the precision of a float
          float height = dot(a, u_up) - u_floor;
          float t = height / dot(a - b, u_up);
          if (height < 0.0 || t < 0.0) discard;
          vec3 p = a + t * (b - a);
          if (u_pass == 1) {
            outputF = vec4(occlusion(p, 0.0, 1e-6));
            return;
          }
          vec4 q = u_viewProj * vec4(p, 1.0);
          float floorDepth = 0.5 * q.z / q.w + 0.5;
          // draw it once, just behind the transparent layer in front of it
          float minDepth = u_peeled == 1 ? texture(t_minDepth, tCoord).r : 0.0;
          if (floorDepth > depth || floorDepth <= minDepth) discard;
          // 4 by 4 neighbor pixels, read 2 by 2
          vec2 side = vec2(1.0) / vec2(textureSize(t_floor, 0));
          dark = 0.25 * (texture(t_floor, tCoord + side).r + texture(t_floor, tCoord - side).r
                       + texture(t_floor, tCoord + vec2(side.x, -side.y)).r + texture(t_floor, tCoord + vec2(-side.x, side.y)).r);
        } else {
          if (depth >= 1.0) discard;
          // cosine between the normal and the light, 1 when there is no normal
          vec4 drawn = texture(t_normal, tCoord);
          vec3 n = (2.0 * drawn.rgb / max(drawn.a, 1e-3) - vec3(1.0));
          bool known = abs(length(n) - 1.0) < 0.15;
          float facing = known ? dot(normalize(n), u_toLightInView) : 1.0;
          if (u_pass == 3) {
            // at grazing angles, smooth shaded triangles would cast shadows on each other,
            // so the shadow is replaced by a smooth fade
            float grazing = 1.0 - smoothstep(0.2, 0.7, facing);
            if (known && grazing > 0.0) grazing *= smoothstep(0.0, 1.0, 10.0 * u_contact.y * bend(depth, n));
            float slope = min(sqrt(1.0 - min(facing * facing, 1.0)) / max(facing, 0.01) + 0.3, 3.0);
            outputF = vec4(occlusion(worldAt(tCoord, depth), slope, mix(u_contact.x, u_contact.y, grazing)));
            return;
          }
          float lit = smoothstep(0.0, 0.9, facing);
          dark = 1.0 - lit * (1.0 - smoothMask(depth, known ? normalize(n) : vec3(0.0, 0.0, 1.0)));
        }
        outputF = vec4(0.0, 0.0, 0.0, u_darkness * dark);
      }
)"};

// Added to the materials of polyscope, so that each structure also writes its normal in view space.
// This has no effect until a second texture is attached to the scene.
const gfx::ShaderReplacementRule kWriteNormal(
    "SLOPE_WRITE_NORMAL",
    {{"FRAG_DECLARATIONS", "layout(location = 1) out vec4 slopeNormal;"},
     {"GENERATE_LIT_COLOR", "slopeNormal = vec4(0.5 * normalize(shadeNormal) + vec3(0.5), 1.0);"}});

// The cone of polyscope has holes when the angle of the ray is close to the angle of the cone.
// The arrows use this one instead.
const gfx::ShaderReplacementRule kStableCone(
    "SLOPE_STABLE_CONE",
    {{"FRAG_DECLARATIONS", R"(
        bool slopeRayCone(vec3 start, vec3 dir, vec3 base, vec3 tip, float radius, out float tHit, out vec3 pHit, out vec3 nHit) {
          tHit = 1e25;
          pHit = vec3(777.0);
          nHit = vec3(777.0);
          dir = normalize(dir);
          float height = max(length(tip - base), 1e-6);
          vec3 axis = (base - tip) / height;
          float k = height * height / (height * height + radius * radius);
          // start from the point of the ray closest to the tip, for the precision
          float ahead = dot(tip - start, dir);
          vec3 o = start + ahead * dir - tip;
          float da = dot(dir, axis);
          float oa = dot(o, axis);
          float a = da * da - k;
          float b = da * oa - dot(dir, o) * k;
          float c = oa * oa - dot(o, o) * k;
          float disc = b * b - a * c;
          if (disc >= 0.0) {
            float q = -(b + (b < 0.0 ? -1.0 : 1.0) * sqrt(disc));
            vec2 t = vec2(abs(a) > 1e-9 ? q / a : 1e25, abs(q) > 1e-20 ? c / q : 1e25);
            for (int i = 0; i < 2; i++) {
              vec3 p = o + t[i] * dir;
              float y = dot(p, axis);
              if (y >= 0.0 && y <= height && t[i] + ahead >= 0.0 && t[i] + ahead < tHit) {
                tHit = t[i] + ahead;
                pHit = tip + p;
                nHit = normalize(k * p - y * axis);
              }
            }
          }
          float cap = abs(da) > 1e-9 ? (height - oa) / da : 1e25;
          vec3 q = o + cap * dir - height * axis;
          if (dot(q, q) <= radius * radius && cap + ahead >= 0.0 && cap + ahead < tHit) {
            tHit = cap + ahead;
            pHit = tip + o + cap * dir;
            nHit = axis;
          }
          return tHit < 1e25;
        }
      )"},
     // rename only the call, because the original function is defined after it
     {"BUILD_RAY_FOR_FRAGMENT", "\n#define rayConeIntersection slopeRayCone\n"},
     {"GENERATE_LIT_COLOR", "\n#undef rayConeIntersection\n"}});

// Polyscope closes each segment of a tube with flat discs. Their edges appear as dots at the joints.
// This version has no discs, because a sphere already covers each joint.
const gfx::ShaderReplacementRule kSmoothTube(
    "SLOPE_SMOOTH_TUBE",
    {{"FRAG_DECLARATIONS", R"(
        bool slopeRayTube(vec3 start, vec3 dir, vec3 tail, vec3 tip, float tailRadius, float tipRadius, out float tHit, out vec3 pHit, out vec3 nHit) {
          tHit = 1e25;
          pHit = vec3(777.0);
          nHit = vec3(777.0);
          dir = normalize(dir);
          float len = max(length(tip - tail), 1e-6);
          vec3 axis = (tip - tail) / len;
          float slope = (tipRadius - tailRadius) / len;
          // start from the point of the ray closest to the tail, for the precision
          float ahead = dot(tail - start, dir);
          vec3 o = start + ahead * dir - tail;
          float da = dot(dir, axis);
          float oa = dot(o, axis);
          vec3 u = dir - da * axis;
          vec3 v = o - oa * axis;
          float r = tailRadius + slope * oa;
          float a = dot(u, u) - slope * da * slope * da;
          float b = dot(u, v) - r * slope * da;
          float c = dot(v, v) - r * r;
          float disc = b * b - a * c;
          if (disc < 0.0 || abs(a) < 1e-12) return false;
          float t = (-b - sqrt(disc)) / a;
          if (t + ahead < 0.0) t = (-b + sqrt(disc)) / a;
          float y = oa + t * da;
          if (t + ahead < 0.0 || y < 0.0 || y > len) return false;
          tHit = t + ahead;
          pHit = tail + o + t * dir;
          nHit = normalize(v + t * u);
          return true;
        }
      )"},
     {"BUILD_RAY_FOR_FRAGMENT", "\n#define rayTaperedCylinderIntersection slopeRayTube\n"},
     {"GENERATE_LIT_COLOR", "\n#undef rayTaperedCylinderIntersection\n"}});

// The rays of spheres, tubes and arrows start at the near plane. The light is very far, so starting
// from it would not be precise enough for small objects.
const gfx::ShaderReplacementRule kStartNear(
    "SLOPE_START_NEAR",
    {{"BUILD_RAY_FOR_FRAGMENT",
      "if (u_projMatrix[3][3] == 0.0) rayStart += rayDir * (u_projMatrix[3][2] / (1.0 - u_projMatrix[2][2])) / rayDir.z;"}});

// Depth maps of the light, one for the opaque structures and one for the transparent ones.
// The regions are side by side in each map.
struct LightMap {
    int size = 0, columns = 1;
    std::shared_ptr<gfx::TextureBuffer> color, depth;
    std::shared_ptr<gfx::FrameBuffer> frame;

    LightMap(int size, int columns) : size(size), columns(columns) {
        color = gfx::engine->generateTextureBuffer(ps::TextureFormat::RGBA8, size * columns, size);
        depth = gfx::engine->generateTextureBuffer(ps::TextureFormat::DEPTH24, size * columns, size);
        frame = gfx::engine->generateFrameBuffer(size * columns, size);
        frame->addColorBuffer(color);
        frame->addDepthBuffer(depth);
        frame->setDrawBuffers();
        frame->clearColor = glm::vec3(0);
        frame->clearAlpha = 0;
    }
    void bindColumn(int i) {
        frame->setViewport(i * size, 0, size, size);
        frame->bindForRendering();
    }
};

// Opacity of the shadows set by Shadows::Cast, without the structures at 1.
std::map<const ps::Structure*, float>& castOpacity() {
    static std::map<const ps::Structure*, float> opacity;
    return opacity;
}

float castOpacityOf(ps::Structure* s) {
    const auto it = castOpacity().find(s);
    return it == castOpacity().end() ? 1.f : it->second;
}

// Current bounding box of a structure. The one of polyscope is only computed at registration.
shadow_fit::Caster casterOf(ps::Structure* s) {
    glm::vec3 lo(INFINITY), hi(-INFINITY);
    auto add = [&](gfx::ManagedBuffer<glm::vec3>& buffer, float r) {
        buffer.ensureHostBufferPopulated();
        const glm::vec3* points = buffer.begin();
        const size_t count = buffer.end() - points;
        const glm::mat4 T = s->getTransform();
        const size_t stride = 1 + count / 20000;
        for (size_t i = 0; i < count; i += stride) {
            const glm::vec3 p(T * glm::vec4(points[i], 1));
            lo = glm::min(lo, p - r);
            hi = glm::max(hi, p + r);
        }
    };
    auto* mesh = dynamic_cast<ps::SurfaceMesh*>(s);
    if (mesh)
        add(mesh->vertexPositions, 0);
    else if (auto* p = dynamic_cast<ps::PointCloud*>(s))
        add(p->points, float(p->getPointRadius()));
    else if (auto* c = dynamic_cast<ps::CurveNetwork*>(s))
        add(c->nodePositions, c->getRadius());
    else
        std::tie(lo, hi) = s->boundingBox();
    // 1 above an opacity of 0.25, because a transparent object is also on the floor
    return {lo, hi, std::clamp(4 * s->getTransparency(), 0.f, 1.f), mesh != nullptr};
}

// Part of the window that the active viewport covers, as x, y, width and height between 0 and 1.
std::array<float, 4> activeRectangle() {
    const auto& p = ps::view::getViewportParameters(ps::view::getActiveViewportIndex());
    const float w = float(ps::view::bufferWidth), h = float(ps::view::bufferHeight);
    return {p.viewportPosX / w, p.viewportPosY / h, p.viewportBufferWidth / w, p.viewportBufferHeight / h};
}

// Limits the drawing to the active viewport and a margin in pixels, for a target of this size.
void clipToViewport(int w, int h, int margin = 0) {
    const auto r = activeRectangle();
    if (r == std::array<float, 4>{0, 0, 1, 1})
        return;
    const int x0 = std::max(0, int(std::round(r[0] * w)) - margin), x1 = std::min(w, int(std::round((r[0] + r[2]) * w)) + margin);
    const int y0 = std::max(0, int(std::round((1 - r[1] - r[3]) * h)) - margin), y1 = std::min(h, int(std::round((1 - r[1]) * h)) + margin);
    gfx::engine->setScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
}

// Texture written by the prepare passes, at the size of the scene or half of it.
struct Layer {
    std::shared_ptr<gfx::TextureBuffer> color;
    std::shared_ptr<gfx::FrameBuffer> frame;

    // Returns true when the texture was created again.
    bool fit(int w, int h) {
        if (color && int(color->getSizeX()) == w && int(color->getSizeY()) == h)
            return false;
        color = gfx::engine->generateTextureBuffer(ps::TextureFormat::RGBA8, w, h);
        color->setFilterMode(ps::FilterMode::Linear);
        frame = gfx::engine->generateFrameBuffer(w, h);
        frame->addColorBuffer(color);
        frame->setDrawBuffers();
        frame->setViewport(0, 0, w, h);
        frame->clearColor = glm::vec3(0);
        frame->clearAlpha = 0;
        return true;
    }
    // Clears only the active viewport, because all the viewports share the texture.
    void bind() {
        frame->bindForRendering();
        clipToViewport(int(color->getSizeX()), int(color->getSizeY()), 2); // margin for the blur
        frame->clear();
        gfx::engine->setDepthMode(ps::DepthMode::Disable);
        gfx::engine->setBlendMode(ps::BlendMode::Disable);
    }
};

// Moves the polyscope camera to the light. The destructor restores it.
class LightView {
    const glm::mat4 view = ps::view::viewMat;
    const float fov = ps::view::fov;
    // polyscope takes the aspect ratio from the active viewport
    ps::view::ViewParameters& viewport = ps::state::globalContext.viewportParameters[ps::view::getActiveViewportIndex()];
    const int w = viewport.viewportBufferWidth, h = viewport.viewportBufferHeight;
    const bool clip = ps::view::overrideClipPlanes;
    const float near = ps::view::overrideNearClipRelative, far = ps::view::overrideFarClipRelative;

public:
    // The eye only depends on the scene, so the shape of a shadow does not depend on the camera.
    LightView(const glm::vec3& to_light, const shadow_fit::Region& region, const glm::vec3& scene_center, float scene_radius, int size) {
        // use a far eye with a small fov, because an orthographic projection would recompile the shaders
        const float radius = region.radius, scale = ps::state::lengthScale, dist = 40 * scene_radius;
        const bool ortho = ps::view::projectionMode == ps::ProjectionMode::Orthographic;
        const glm::vec3 up = std::abs(to_light.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0);
        ps::view::viewMat = glm::lookAt(scene_center + dist * to_light, region.center, up);
        ps::view::fov = glm::degrees(2 * (ortho ? std::atan(radius / (2 * scale)) : std::asin(radius / dist)));
        viewport.viewportBufferWidth = viewport.viewportBufferHeight = size;
        ps::view::overrideClipPlanes = true;
        ps::view::overrideNearClipRelative = (dist - region.front) / scale;
        ps::view::overrideFarClipRelative = (dist + region.back) / scale;
    }
    ~LightView() {
        ps::view::viewMat = view;
        ps::view::fov = fov;
        viewport.viewportBufferWidth = w;
        viewport.viewportBufferHeight = h;
        ps::view::overrideClipPlanes = clip;
        ps::view::overrideNearClipRelative = near;
        ps::view::overrideFarClipRelative = far;
    }
};

glm::mat4 viewProjection() {
    return ps::view::getCameraPerspectiveMatrix() * ps::view::getCameraViewMatrix();
}

// The passes read the textures of the whole window, so they use its projection.
glm::mat4 windowProjection() {
    const auto r = activeRectangle();
    const glm::mat4 P = ps::view::getCameraPerspectiveMatrix();
    return r == std::array<float, 4>{0, 0, 1, 1} ? P : Canvas::widen(P, r);
}

// Values used by the automatic settings. They are computed once per slide, so animations do not change them.
class SceneMeasure {
public:
    struct Result {
        float unit = 0;
        shadow_fit::Floor floor;
    };

    const Result& at(int visit, float transition, const std::function<Result()>& take) {
        if (visit != current) {
            // the previous slide has no shadows, so there is nothing to interpolate from
            first = visit != current + 1;
            left = shown;
            current = visit;
            arrived = false;
        }
        // the objects of the slide appear at the middle of the transition
        const float t = first ? 1 : glm::smoothstep(0.5f, 1.f, transition);
        if (!arrived && t > 0)
            reached = take();
        arrived = transition >= 1;
        shown.unit = glm::mix(left.unit, reached.unit, t);
        shown.floor.height = glm::mix(left.floor.height, reached.floor.height, t);
        shown.floor.share = glm::mix(left.floor.share, reached.floor.share, t);
        return shown;
    }

private:
    Result left, reached, shown;
    int current = -2;
    bool first = true, arrived = false;
};

// Lighting of one viewport.
struct Lighting {
    std::unique_ptr<LightMap> opaque, faded;
    std::vector<shadow_fit::Region> regions;
    glm::mat4 light_view_proj[2];
    float scene_radius = 0, object_size = 0;
    SceneMeasure measure;
    // settings of this frame, including the automatic ones
    float softness = 0, floor_height = 0, floor_darkness = 0;
    bool has_casters = false, has_faded = false;
};

// Structure without geometry. Polyscope calls its drawDelayed after the scene is drawn.
class ShadowPass : public ps::Structure {
public:
    static constexpr const char* type = "Slope Shadows";
    Shadows::Values values;
    int visit = 0;
    float transition = 1;

    ShadowPass() : Structure("shadows", type) {}

    // Deletes the maps of the viewports that are not on screen.
    void forgetHidden() {
        std::erase_if(lights, [](const auto& l) { return l.first && !l.first->onScreen(); });
    }

    void drawDelayed() override {
        if (values.darkness <= 0)
            return;
        Viewport* drawn = Viewport::Drawn();
        light = &lights[drawn];
        // CameraView::destination needs the camera of this viewport
        std::optional<Viewport::Scope> scope;
        if (drawn)
            scope.emplace(*drawn);
        // polyscope clips to the viewport, which would also cut the maps. This saves the clipping and removes it
        gfx::engine->pushBindFramebufferForRendering(*SceneBuffers::frame());
        // the maps are drawn for the first transparent layer and reused for the others
        if (!ps::internal::renderPassIsRedraw) {
            light->has_casters = drawMaps();
            if (light->has_casters) {
                useMaps();
                if (light->floor_darkness > 0)
                    prepareFloor();
            }
        } else if (light->has_casters)
            useMaps();
        if (light->has_casters)
            shade();
        gfx::engine->popBindFramebufferForRendering();
        gfx::engine->applyTransparencySettings();
    }

    void draw() override {}
    void drawPick() override {}
    void drawPickDelayed() override {}
    void buildCustomUI() override {}
    void buildPickUI(const ps::PickResult&) override {}
    std::string typeName() override { return type; }
    bool hasExtents() override { return false; }

protected:
    void updateObjectSpaceBounds() override {}

private:
    // lighting of each viewport on screen, with a null key when the show has no viewports
    std::map<const Viewport*, Lighting> lights;
    // lighting of the active viewport
    Lighting* light = nullptr;
    // two programs, because a program cannot read the texture it writes
    std::shared_ptr<gfx::ShaderProgram> program, prepare_program;
    // Shadow of the whole floor at half resolution. The final pass removes the hidden parts.
    Layer floor;
    // Shadow of the surfaces, before the average.
    Layer mask;
    // colors of the scene without the depth, because the shader reads the depth
    std::shared_ptr<gfx::FrameBuffer> target;
    std::shared_ptr<gfx::TextureBuffer> normal;
    // attached once to the scene buffer of polyscope
    static inline std::weak_ptr<gfx::TextureBuffer> shared_normal;

    glm::vec3 toLight() const {
        return glm::normalize(glm::vec3(values.from.x(), values.from.y(), values.from.z()));
    }
    glm::vec3 up() const { return glm::vec3(values.up.x(), values.up.y(), values.up.z()); }

    void prepare() {
        dynamic_cast<GLEngine&>(*gfx::engine).registerShaderProgram("SLOPE_SHADOWS", {gfx::backend_openGL3::TEXTURE_DRAW_VERT_SHADER, kShadowFrag}, ps::DrawMode::Triangles);
        // polyscope then clears and resizes it with the scene
        normal = shared_normal.lock();
        if (!normal) {
            const auto& color = SceneBuffers::color();
            normal = gfx::engine->generateTextureBuffer(ps::TextureFormat::RGBA16F, color->getSizeX(), color->getSizeY());
            SceneBuffers::frame()->addColorBuffer(normal);
            SceneBuffers::frame()->setDrawBuffers();
            shared_normal = normal;
        }
        for (auto* p : {&program, &prepare_program}) {
            *p = gfx::engine->requestShader("SLOPE_SHADOWS", {}, gfx::ShaderReplacementDefaults::Process);
            (*p)->setAttribute("a_position", gfx::engine->screenTrianglesCoords());
            (*p)->setDrawCount(gfx::engine->screenTrianglesCoords().size());
            (*p)->setTextureFromBuffer("t_depth", SceneBuffers::depth().get());
            (*p)->setTextureFromBuffer("t_minDepth", SceneBuffers::minDepth().get());
            (*p)->setTextureFromBuffer("t_normal", normal.get());
            // the prepare passes do not read these two textures, the other passes set them later
            (*p)->setTextureFromBuffer("t_floor", normal.get());
            (*p)->setTextureFromBuffer("t_mask", normal.get());
        }
    }

    // Sharp shadows need a large map. Soft shadows use a small one, which is faster.
    void fitMaps() {
        const int columns = std::max(int(light->regions.size()), light->opaque ? light->opaque->columns : 1);
        const Viewport* drawn = Viewport::Drawn();
        // limits the memory, because each viewport has its own maps
        const int largest = light->regions.size() > 1 || (drawn && !drawn->isMain()) ? 2048 : 4096;
        int size = 1024;
        while (size < largest && light->softness * size < 16 * light->regions[0].radius)
            size *= 2;
        if (!light->opaque || light->opaque->size != size || light->opaque->columns != columns) {
            light->opaque = std::make_unique<LightMap>(size, columns);
            light->faded.reset();
        }
        if (light->has_faded && !light->faded)
            light->faded = std::make_unique<LightMap>(size, columns);
    }

    // The faded textures must be set even when the shader does not read them.
    void useMaps() {
        const LightMap& faded = light->faded ? *light->faded : *light->opaque;
        for (auto& p : {program, prepare_program}) {
            p->setTextureFromBuffer("t_opaqueDepth", light->opaque->depth.get());
            p->setTextureFromBuffer("t_opaqueColor", light->opaque->color.get());
            p->setTextureFromBuffer("t_fadedDepth", faded.depth.get());
            p->setTextureFromBuffer("t_fadedColor", faded.color.get());
        }
    }
    float texel(int i) const { return 2 * light->regions[i].radius / light->opaque->size; }
    // At least the size of a map pixel, to avoid aliasing.
    float softnessIn(int i) const { return std::max(light->softness, 3 * texel(i)); }

    // Created again when the window is resized, because a resize would clear the shared scene texture.
    void bindTarget() {
        const auto& color = SceneBuffers::color();
        if (!target || target->getSizeX() != color->getSizeX() || target->getSizeY() != color->getSizeY()) {
            target = gfx::engine->generateFrameBuffer(color->getSizeX(), color->getSizeY());
            target->addColorBuffer(color);
            target->setDrawBuffers();
            target->setViewport(0, 0, color->getSizeX(), color->getSizeY());
        }
        target->bindForRendering();
        clipToViewport(color->getSizeX(), color->getSizeY());
    }

    bool drawMaps() {
        std::vector<ps::Structure*> structures;
        std::vector<shadow_fit::Caster> casters;
        for (auto& [kind, all] : ps::state::structures)
            for (auto& [name, s] : all)
                if (s->isEnabled() && s->hasExtents() && s->getViewportVisibility()) {
                    const auto c = casterOf(s.get());
                    if (!(c.radius() >= 0) || !std::isfinite(c.radius()))
                        continue;
                    structures.push_back(s.get());
                    casters.push_back(c);
                }
        if (casters.empty())
            return false;
        const shadow_fit::Caster whole = shadow_fit::around(casters);
        light->scene_radius = 1.1f * whole.radius();
        if (light->scene_radius <= 0)
            return false;
        if (!program)
            prepare();

        light->object_size = shadow_fit::size(casters);
        const auto& [unit, under] = light->measure.at(visit, transition, [&]() -> SceneMeasure::Result {
            const float seen = shadow_fit::regions(casters, toLight(), CameraView::destination(), up(), std::nullopt, 0)[0].radius;
            return {0.02f * std::min(light->object_size, seen), shadow_fit::floorUnder(casters, up())};
        });
        light->softness = float(values.softness) * unit;
        light->floor_height = glm::mix(float(values.floor), under.height, float(values.auto_floor));
        light->floor_darkness = float(values.floor_darkness) * glm::mix(1.f, under.share, float(values.auto_floor));

        const std::optional<float> floor_seen = light->floor_darkness > 0 ? std::optional(light->floor_height) : std::nullopt;
        light->regions = shadow_fit::regions(casters, toLight(), viewProjection(), up(), floor_seen, 2 * light->softness, light->regions);
        light->has_faded = std::any_of(structures.begin(), structures.end(), [](auto* s) { return s->getTransparency() * castOpacityOf(s) < 1; });
        fitMaps();
        // the structures read this depth in the maps too, and polyscope only clears it inside the viewports
        if (ps::options::transparencyMode == ps::TransparencyMode::Pretty) {
            gfx::engine->setDepthMode(ps::DepthMode::Less);
            SceneBuffers::minDepthFrame()->clear();
        }
        for (auto* map : {light->opaque.get(), light->faded.get()}) {
            if (map == light->faded.get() && !light->has_faded)
                break;
            map->bindColumn(0);
            map->frame->clear();
            for (int i = 0; i < int(light->regions.size()); i++) {
                const LightView from_light(toLight(), light->regions[i], whole.center(), light->scene_radius, map->size);
                light->light_view_proj[i] = viewProjection();
                map->bindColumn(i);
                gfx::engine->setDepthMode(ps::DepthMode::Less);
                gfx::engine->setBlendMode(ps::BlendMode::Disable); // the alpha channel contains the opacity
                for (size_t k = 0; k < structures.size(); k++) {
                    const float opacity = castOpacityOf(structures[k]);
                    const bool see_through = structures[k]->getTransparency() * opacity < 1;
                    if (opacity <= 0 || see_through != (map == light->faded.get()) || !inSight(casters[k], light->regions[i]))
                        continue;
                    if (opacity < 1) {
                        // multiply the opacity here, because polyscope only writes it in transparent scenes
                        glEnable(GL_BLEND);
                        glBlendColor(0, 0, 0, opacity);
                        glBlendFunc(GL_CONSTANT_ALPHA, GL_ZERO);
                    }
                    structures[k]->draw();
                    gfx::engine->setBlendMode(ps::BlendMode::Disable);
                }
            }
        }
        return true;
    }

    // False when the shadow of the object is outside the region.
    bool inSight(const shadow_fit::Caster& c, const shadow_fit::Region& r) const {
        const glm::vec3 d = c.center() - r.center;
        const float along = glm::dot(d, toLight());
        // half the diagonal of the square, with a margin because the light is not exactly parallel
        return glm::length(d - along * toLight()) < 1.5f * r.radius + c.radius();
    }

    void setUniforms(gfx::ShaderProgram& p) {
        const glm::mat4 P = windowProjection();
        glm::mat4 VP = P * ps::view::getCameraViewMatrix(), inv = glm::mat4(glm::inverse(glm::dmat4(VP)));
        glm::mat4 inv_proj = glm::mat4(glm::inverse(glm::dmat4(P)));
        p.setUniform("u_invProj", glm::value_ptr(inv_proj));
        p.setUniform("u_viewProj", glm::value_ptr(VP));
        p.setUniform("u_invViewProj", glm::value_ptr(inv));
        const int wide = int(light->regions.size()) - 1;
        p.setUniform("u_lightViewProj", glm::value_ptr(light->light_view_proj[0]));
        p.setUniform("u_lightViewProjWide", glm::value_ptr(light->light_view_proj[wide]));
        p.setUniform("u_toLight", toLight());
        p.setUniform("u_toLightInView", glm::mat3(ps::view::getCameraViewMatrix()) * toLight());
        p.setUniform("u_up", up());
        const glm::vec2 soft(softnessIn(0), softnessIn(wide));
        p.setUniform("u_softness", soft);
        p.setUniform("u_bias", glm::vec2(2 * texel(0), 2 * texel(wide)));
        p.setUniform("u_reach", soft / glm::vec2(light->regions[0].radius, light->regions[wide].radius));
        // the depth is almost linear because the light is far
        p.setUniform("u_depth", glm::vec2(light->regions[0].front + light->regions[0].back, light->regions[wide].front + light->regions[wide].back));
        // smaller contact for sharp shadows, so that small objects have a shadow
        const float round = std::min(light->scene_radius, 3 * light->object_size);
        p.setUniform("u_contact", glm::vec2(std::min(0.008f * round, 2 * soft.x), 0.1f * round + 2 * soft.x));
        p.setUniform("u_regions", int(light->regions.size()));
        p.setUniform("u_columns", light->opaque->columns);
        p.setUniform("u_hasFaded", int(light->has_faded));
        p.setUniform("u_floor", light->floor_height);
        p.setUniform("u_peeled", int(ps::internal::renderPassIsRedraw));
    }

    // Half resolution is enough because the shadow is blurred.
    void prepareFloor() {
        if (floor.fit(SceneBuffers::color()->getSizeX() / 2, SceneBuffers::color()->getSizeY() / 2))
            program->setTextureFromBuffer("t_floor", floor.color.get());
        floor.bind();
        setUniforms(*prepare_program);
        prepare_program->setUniform("u_pass", 1);
        prepare_program->setUniform("u_samples", 12.f);
        prepare_program->setUniform("u_darkness", 1.f);
        prepare_program->draw();
    }

    void prepareSurfaces() {
        if (mask.fit(SceneBuffers::color()->getSizeX(), SceneBuffers::color()->getSizeY()))
            program->setTextureFromBuffer("t_mask", mask.color.get());
        mask.bind();
        setUniforms(*prepare_program);
        prepare_program->setUniform("u_pass", 3);
        prepare_program->setUniform("u_samples", 8.f);
        prepare_program->setUniform("u_darkness", 1.f);
        prepare_program->draw();
    }

    void shade() {
        prepareSurfaces();
        bindTarget();
        gfx::engine->setDepthMode(ps::DepthMode::Disable);
        gfx::engine->setBlendMode(ps::BlendMode::AlphaOver);
        setUniforms(*program);
        program->setUniform("u_samples", 1.f);

        // a shadow does not change the opacity of a transparent surface
        gfx::engine->setColorMask({true, true, true, false});
        program->setUniform("u_pass", 0);
        program->setUniform("u_darkness", float(values.darkness));
        program->draw();
        gfx::engine->setColorMask();

        if (light->floor_darkness > 0) {
            program->setUniform("u_pass", 2);
            program->setUniform("u_darkness", light->floor_darkness);
            program->draw();
        }
    }
};

} // namespace

void Shadows::Init() {
    auto* engine = dynamic_cast<GLEngine*>(gfx::engine);
    if (!engine)
        return;
    engine->registerShaderRule(kWriteNormal.ruleName, kWriteNormal);
    engine->registerShaderRule(kStartNear.ruleName, kStartNear);
    engine->registerShaderRule(kStableCone.ruleName, kStableCone);
    engine->registerShaderRule(kSmoothTube.ruleName, kSmoothTube);
    for (auto& m : engine->materials)
        for (const auto& rule : {kWriteNormal.ruleName, kStartNear.ruleName, kStableCone.ruleName, kSmoothTube.ruleName})
            m->rules.push_back(rule);
}

void Shadows::Apply(const Values& v, int visit, parameter transition) {
    // find it by name, because polyscope may have removed all the structures
    const bool there = polyscope::hasStructure(ShadowPass::type, "shadows");
    if (!there && v.darkness <= 0)
        return;
    if (!there)
        polyscope::registerStructure(new ShadowPass());
    auto* pass = static_cast<ShadowPass*>(polyscope::getStructure(ShadowPass::type, "shadows"));
    pass->values = v;
    pass->forgetHidden();
    pass->visit = visit;
    pass->transition = float(transition);
}

void Shadows::Cast(polyscope::Structure* s, scalar opacity) {
    if (opacity < 1)
        castOpacity()[s] = float(opacity);
    else
        castOpacity().erase(s);
}

} // namespace slope
