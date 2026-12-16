// Stands in for glad in a browser build: WebGL2 entry points, plus the desktop calls polyscope makes.
#pragma once
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <cstdio>
#include <vector>

inline int gladLoadGL() { return 1; }

#define GL_GEOMETRY_SHADER 0x8DD9
#define GL_LINES_ADJACENCY 0x000A
#define GL_LINE_STRIP_ADJACENCY 0x000B
#define GL_TRIANGLES_ADJACENCY 0x000C
#define GL_PRIMITIVE_RESTART 0x8F9D
#define GL_TEXTURE_1D GL_TEXTURE_2D // a 1D texture is a 2D one of height 1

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
#define glGetBufferSubData(...) webgl::unsupported("glGetBufferSubData")
#define glVertexAttribPointer webgl::vertexAttribPointer
