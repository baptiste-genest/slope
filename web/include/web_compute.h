// What polyscope computes with transform feedback, on the memory copies of glad.h. Same formulas as compute_shaders.cpp.
#pragma once
#include "polyscope/render/opengl/gl_engine.h"

namespace webcompute {
using Buffer = std::shared_ptr<polyscope::render::AttributeBuffer>;

inline GLuint handle(const Buffer& b) {
  return std::dynamic_pointer_cast<polyscope::render::backend_openGL3::GLAttributeBuffer>(b)->getHandle();
}
template <class T>
const T* read(const Buffer& b) {
  return reinterpret_cast<const T*>(webgl::copies[handle(b)].bytes.data());
}
// Writes count elements of dst.
template <class T>
void write(const Buffer& dst, size_t count, const std::vector<T>& values) {
  if (!dst->isSet() || size_t(dst->getBufferSize()) < count) dst->setBufferSize(count);
  if (values.empty()) return;
  glBindBuffer(GL_ARRAY_BUFFER, handle(dst));
  glBufferSubData(GL_ARRAY_BUFFER, 0, values.size() * sizeof(T), values.data());
}

inline void gather(const Buffer& src, const Buffer& indices, const Buffer& dst, size_t count, size_t words, size_t stride, size_t offset) {
  const uint32_t* from = read<uint32_t>(src);
  const uint32_t* at = read<uint32_t>(indices);
  std::vector<uint32_t> out(count * words);
  for (size_t i = 0; i < count; i++)
    std::copy_n(from + at[i * stride + offset] * words, words, out.data() + i * words);
  write(dst, count, out);
}

inline void polygonNormals(const Buffer& positions, const Buffer& starts, const Buffer& entries, const Buffer& dst, size_t count) {
  const glm::vec3* p = read<glm::vec3>(positions);
  const uint32_t* start = read<uint32_t>(starts);
  const uint32_t* entry = read<uint32_t>(entries);
  std::vector<glm::vec3> out(count);
  for (size_t i = 0; i < count; i++) {
    const uint32_t* v = entry + start[i];
    const uint32_t degree = start[i + 1] - start[i];
    glm::vec3 n(0);
    if (degree == 3)
      n = glm::cross(p[v[1]] - p[v[0]], p[v[2]] - p[v[0]]);
    else
      for (uint32_t j = 0; j < degree; j++) {
        const glm::vec3 a = p[v[j]], b = p[v[(j + 1) % degree]], c = p[v[(j + 2) % degree]];
        n += glm::cross(c - b, a - b);
      }
    out[i] = glm::normalize(n);
  }
  write(dst, count, out);
}

inline void averages(const Buffer& src, const Buffer& starts, const Buffer& entries, const Buffer& dst, size_t count) {
  const glm::vec3* p = read<glm::vec3>(src);
  const uint32_t* start = read<uint32_t>(starts);
  const uint32_t* entry = read<uint32_t>(entries);
  std::vector<glm::vec3> out(count, glm::vec3(0));
  for (size_t i = 0; i < count; i++) {
    for (uint32_t j = start[i]; j < start[i + 1]; j++) out[i] += p[entry[j]];
    if (start[i + 1] > start[i]) out[i] /= float(start[i + 1] - start[i]);
  }
  write(dst, count, out);
}

inline void pairAverages(const Buffer& src, const Buffer& pairs, const Buffer& dst, size_t count) {
  const glm::vec3* p = read<glm::vec3>(src);
  const glm::uvec2* pair = read<glm::uvec2>(pairs);
  std::vector<glm::vec3> out(count);
  for (size_t i = 0; i < count; i++) out[i] = 0.5f * (p[pair[i].x] + p[pair[i].y]);
  write(dst, count, out);
}

inline void linear(const Buffer& dst, size_t count, glm::uvec2 start, glm::uvec2 step, glm::uvec2 mod) {
  std::vector<glm::uvec2> out(count);
  for (size_t i = 0; i < count; i++) {
    const glm::uvec2 v = start + uint32_t(i) * step;
    out[i] = {mod.x > 0 ? v.x % mod.x : v.x, mod.y > 0 ? v.y % mod.y : v.y};
  }
  write(dst, count, out);
}

inline void affine(const Buffer& src, const Buffer& dst, size_t count, glm::vec3 scale, glm::vec3 offset) {
  const glm::ivec3* v = read<glm::ivec3>(src);
  std::vector<glm::vec3> out(count);
  for (size_t i = 0; i < count; i++) out[i] = offset + glm::vec3(v[i]) * scale;
  write(dst, count, out);
}
} // namespace webcompute
