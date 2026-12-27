// Stands in for glad in a browser build: WebGL2 entry points, plus the desktop calls polyscope makes.
#pragma once
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

inline int gladLoadGL() { return 1; }

#define GL_GEOMETRY_SHADER 0x8DD9
#define GL_LINES_ADJACENCY 0x000A
#define GL_LINE_STRIP_ADJACENCY 0x000B
#define GL_TRIANGLES_ADJACENCY 0x000C
#define GL_PRIMITIVE_RESTART 0x8F9D
#define GL_TEXTURE_1D GL_TEXTURE_2D // a 1D texture is a 2D one of height 1
#ifndef GL_TEXTURE_BUFFER
#define GL_TEXTURE_BUFFER GL_TEXTURE_2D // rows of BUFFER_WIDTH texels, read by the bufferFetch of web_glsl.h
#endif

namespace webgl {
inline void fix(GLint& internal, GLenum format, GLenum& type, const void* data) {
  // 32F colour textures are neither filterable nor all renderable
  if (internal == GL_RGBA32F && format == GL_RGB) internal = GL_RGB16F;
  if (internal == GL_DEPTH_COMPONENT24) type = GL_UNSIGNED_INT;
  // an empty texture may come with any type on desktop
  const bool is_float = internal == GL_RGBA16F || internal == GL_RGB16F || internal == GL_RG16F || internal == GL_R16F ||
                        internal == GL_RGBA32F || internal == GL_RGB32F || internal == GL_R32F;
  if (data == nullptr && is_float) type = GL_FLOAT;
}
inline void enable(GLenum c) {
  if (c == GL_TEXTURE_2D || c == GL_PRIMITIVE_RESTART) return; // restart is always on, at 0xFFFFFFFF
  glEnable(c);
}
inline void disable(GLenum c) {
  if (c == GL_PRIMITIVE_RESTART) return;
  glDisable(c);
}
inline void texImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void* d) {
  fix(i, f, ty, d);
  glTexImage2D(t, l, i, w, h, b, f, ty, d);
}
inline void texImage1D(GLenum t, GLint l, GLint i, GLsizei w, GLint b, GLenum f, GLenum ty, const void* d) {
  texImage2D(t, l, i, w, 1, b, f, ty, d);
}
inline void texSubImage1D(GLenum t, GLint l, GLint x, GLsizei w, GLenum f, GLenum ty, const void* d) {
  glTexSubImage2D(t, l, x, 0, w, 1, f, ty, d);
}
inline void renderbufferStorage(GLenum t, GLenum i, GLsizei w, GLsizei h) {
  if (i == GL_RGBA) i = GL_RGBA8;
  if (i == GL_RGB) i = GL_RGB8;
  if (i == GL_DEPTH_COMPONENT) i = GL_DEPTH_COMPONENT24;
  glRenderbufferStorage(t, i, w, h);
}
// an integer attribute must be declared as one
inline void vertexAttribPointer(GLuint i, GLint n, GLenum ty, GLboolean norm, GLsizei stride, const void* p) {
  if (ty == GL_INT || ty == GL_UNSIGNED_INT) glVertexAttribIPointer(i, n, ty, stride, p);
  else glVertexAttribPointer(i, n, ty, norm, stride, p);
}
// WebGL has no texture buffer and no fast way to read a buffer, so the vertex buffers keep a copy in memory
struct Copy {
  std::vector<unsigned char> bytes;
  uint64_t version = 0;
};
inline std::map<GLuint, Copy> copies;
inline uint64_t versions = uint64_t(1) << 40; // never equal to a size
inline GLuint bound = 0;
inline void bindBuffer(GLenum t, GLuint b) {
  if (t == GL_ARRAY_BUFFER) bound = b;
  glBindBuffer(t, b);
}
inline void deleteBuffers(GLsizei n, const GLuint* b) {
  for (GLsizei i = 0; i < n; i++) copies.erase(b[i]);
  glDeleteBuffers(n, b);
}
inline void bufferData(GLenum t, GLsizeiptr size, const void* d, GLenum usage) {
  glBufferData(t, size, d, usage);
  if (t != GL_ARRAY_BUFFER) return;
  Copy& c = copies[bound];
  c.bytes.assign(size, 0);
  if (d && size) std::memcpy(c.bytes.data(), d, size);
  c.version = ++versions;
}
inline void bufferSubData(GLenum t, GLintptr at, GLsizeiptr size, const void* d) {
  glBufferSubData(t, at, size, d);
  if (t != GL_ARRAY_BUFFER || size == 0) return;
  Copy& c = copies[bound];
  if (size_t(at + size) > c.bytes.size()) return; // GL refused it too
  std::memcpy(c.bytes.data() + at, d, size);
  c.version = ++versions;
}
inline void getBufferSubData(GLenum, GLintptr at, GLsizeiptr size, void* d) {
  const Copy& c = copies[bound];
  if (size_t(at + size) <= c.bytes.size()) std::memcpy(d, c.bytes.data() + at, size);
}
constexpr int BUFFER_WIDTH = 2048;
// fills the bound texture with the words of a buffer
inline void texBuffer(GLenum t, GLenum internal, GLuint buffer) {
  std::vector<unsigned char> words = copies[buffer].bytes;
  const GLsizei rows = GLsizei(words.size() / 4 + BUFFER_WIDTH - 1) / BUFFER_WIDTH + (words.empty() ? 1 : 0);
  words.resize(size_t(rows) * BUFFER_WIDTH * 4);
  const GLenum type = internal == GL_R32F ? GL_FLOAT : internal == GL_R32I ? GL_INT : GL_UNSIGNED_INT;
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(t, 0, internal, BUFFER_WIDTH, rows, 0, type == GL_FLOAT ? GL_RED : GL_RED_INTEGER, type, words.data());
  for (GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(t, f, GL_NEAREST);
}
inline void unsupported(const char* what) {
  static int n = 0;
  if (n++ < 20) std::printf("[webgl] %s has no equivalent\n", what);
}
} // namespace webgl

#define glEnable webgl::enable
#define glDisable webgl::disable
#define glTexImage2D webgl::texImage2D
#define glTexImage1D webgl::texImage1D
#define glTexSubImage1D webgl::texSubImage1D
#define glRenderbufferStorage webgl::renderbufferStorage
#define glClearDepth(d) glClearDepthf(float(d))
#define glPrimitiveRestartIndex(i) ((void)(i))
#define glGetTexImage(...) webgl::unsupported("glGetTexImage")
#define glBindBuffer webgl::bindBuffer
#define glDeleteBuffers webgl::deleteBuffers
#define glBufferData webgl::bufferData
#define glBufferSubData webgl::bufferSubData
#define glGetBufferSubData webgl::getBufferSubData
#define glTexBuffer webgl::texBuffer
#define glVertexAttribPointer webgl::vertexAttribPointer
