#include "content/screen_primitives/gpu/Shader.h"
#include "content/authoring/Snippet.h" // bind(name), one namespace with Params
#include "content/config/ReloadErrors.h"
#include "content/polyscope_primitives/SceneBuffers.h"
#include "GLFW/glfw3.h"
#include "polyscope/view.h"
#include "content/screen_primitives/layout/Canvas.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include <glm/gtc/matrix_inverse.hpp>
#include <spdlog/spdlog.h>
#include <fstream>
#include <sstream>
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstddef>
#include <cctype>
#include <set>
#include "extern/stb_image.h"

#if !defined(__APPLE__) && !defined(_WIN32)
#include <dlfcn.h>
#include "extern/stb_image.h"
#endif
#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#endif
#include "../web/include/web_glsl.h"

namespace slope {

// minimal GL loader, through glfwGetProcAddress rather than depending on glad
namespace {

#if !defined(__APPLE__) && !defined(_WIN32)
// the headless EGL backend never initializes GLFW, so resolve without it
void* linuxHeadlessProcAddress(const char* name) {
    static void* gl_handle = []() -> void* {
        void* h = dlopen("libGL.so.1", RTLD_LAZY | RTLD_GLOBAL);
        if (!h) h = dlopen("libGL.so", RTLD_LAZY | RTLD_GLOBAL);
        return h;
    }();
    static void* (*egl_get_proc_address)(const char*) = []() -> void* (*)(const char*) {
        void* h = dlopen("libEGL.so.1", RTLD_LAZY);
        if (!h) h = dlopen("libEGL.so", RTLD_LAZY);
        if (!h) return nullptr;
        return reinterpret_cast<void* (*)(const char*)>(dlsym(h, "eglGetProcAddress"));
    }();

    if (gl_handle)
        if (void* p = dlsym(gl_handle, name))
            return p;
    return egl_get_proc_address ? reinterpret_cast<void*>(egl_get_proc_address(name)) : nullptr;
}
#endif

// GL types (identical redefinitions are harmless if a gl.h is already included)
typedef unsigned int SLGLenum;
typedef unsigned int SLGLuint;
typedef int SLGLint;
typedef int SLGLsizei;
typedef float SLGLfloat;
typedef char SLGLchar;
typedef std::ptrdiff_t SLGLsizeiptr; // GLsizeiptr
typedef std::ptrdiff_t SLGLintptr;   // GLintptr

// constants (2.0+ ones a classic gl.h would not define)
constexpr SLGLenum SL_FRAGMENT_SHADER = 0x8B30;
constexpr SLGLenum SL_VERTEX_SHADER = 0x8B31;
constexpr SLGLenum SL_COMPILE_STATUS = 0x8B81;
constexpr SLGLenum SL_LINK_STATUS = 0x8B82;
constexpr SLGLenum SL_INFO_LOG_LENGTH = 0x8B84;
constexpr SLGLenum SL_FRAMEBUFFER = 0x8D40;
constexpr SLGLenum SL_COLOR_ATTACHMENT0 = 0x8CE0;
constexpr SLGLenum SL_FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr SLGLenum SL_FRAMEBUFFER_BINDING = 0x8CA6;
constexpr SLGLenum SL_CURRENT_PROGRAM = 0x8B8D;
constexpr SLGLenum SL_VERTEX_ARRAY_BINDING = 0x85B5;
constexpr SLGLenum SL_TEXTURE_2D = 0x0DE1;
constexpr SLGLenum SL_TEXTURE_BINDING_2D = 0x8069;
constexpr SLGLenum SL_TEXTURE_MIN_FILTER = 0x2801;
constexpr SLGLenum SL_TEXTURE_MAG_FILTER = 0x2800;
constexpr SLGLenum SL_TEXTURE_WRAP_S = 0x2802;
constexpr SLGLenum SL_TEXTURE_WRAP_T = 0x2803;
constexpr SLGLenum SL_LINEAR = 0x2601;
constexpr SLGLenum SL_CLAMP_TO_EDGE = 0x812F;
constexpr SLGLenum SL_RED = 0x1903;
constexpr SLGLenum SL_RG = 0x8227;
constexpr SLGLenum SL_RGB = 0x1907;
constexpr SLGLenum SL_RGBA = 0x1908;
constexpr SLGLenum SL_R32F = 0x822E;
constexpr SLGLenum SL_R32UI = 0x8236;
constexpr SLGLenum SL_RED_INTEGER = 0x8D94;
constexpr SLGLenum SL_UNSIGNED_INT = 0x1405;
constexpr SLGLenum SL_RG32F = 0x8230;
constexpr SLGLenum SL_RGB32F = 0x8815;
constexpr SLGLenum SL_RGBA32F = 0x8814;
constexpr SLGLenum SL_UNSIGNED_BYTE = 0x1401;
constexpr SLGLenum SL_FLOAT = 0x1406;
constexpr SLGLenum SL_NEAREST = 0x2600;
constexpr SLGLenum SL_REPEAT = 0x2901;
constexpr SLGLenum SL_TEXTURE0 = 0x84C0;
constexpr SLGLenum SL_COLOR_BUFFER_BIT = 0x00004000;
constexpr SLGLenum SL_TRIANGLES = 0x0004;
constexpr SLGLenum SL_VIEWPORT = 0x0BA2;
constexpr SLGLenum SL_DEPTH_TEST = 0x0B71;
constexpr SLGLenum SL_BLEND = 0x0BE2;
constexpr SLGLenum SL_SCISSOR_TEST = 0x0C11;
constexpr SLGLenum SL_SHADER_STORAGE_BUFFER = 0x90D2;
constexpr SLGLenum SL_SHADER_STORAGE_BARRIER_BIT = 0x00002000;
constexpr SLGLenum SL_EXTENSIONS = 0x1F03;
constexpr SLGLenum SL_NUM_EXTENSIONS = 0x821D;
constexpr SLGLenum SL_DYNAMIC_DRAW = 0x88E8;
constexpr SLGLenum SL_MAJOR_VERSION = 0x821B;
constexpr SLGLenum SL_MINOR_VERSION = 0x821C;
constexpr SLGLenum SL_MAX_TEXTURE_IMAGE_UNITS = 0x8872;
constexpr SLGLenum SL_COLOR_CLEAR_VALUE = 0x0C22;
constexpr SLGLenum SL_ACTIVE_UNIFORMS = 0x8B86;
constexpr SLGLenum SL_ACTIVE_UNIFORM_MAX_LENGTH = 0x8B87;

struct GL {
    // shaders / programs
    SLGLuint (*CreateShader)(SLGLenum) = nullptr;
    void (*ShaderSource)(SLGLuint, SLGLsizei, const SLGLchar* const*, const SLGLint*) = nullptr;
    void (*CompileShader)(SLGLuint) = nullptr;
    void (*GetShaderiv)(SLGLuint, SLGLenum, SLGLint*) = nullptr;
    void (*GetShaderInfoLog)(SLGLuint, SLGLsizei, SLGLsizei*, SLGLchar*) = nullptr;
    void (*DeleteShader)(SLGLuint) = nullptr;
    SLGLuint (*CreateProgram)() = nullptr;
    void (*AttachShader)(SLGLuint, SLGLuint) = nullptr;
    void (*LinkProgram)(SLGLuint) = nullptr;
    void (*GetProgramiv)(SLGLuint, SLGLenum, SLGLint*) = nullptr;
    void (*GetProgramInfoLog)(SLGLuint, SLGLsizei, SLGLsizei*, SLGLchar*) = nullptr;
    void (*DeleteProgram)(SLGLuint) = nullptr;
    void (*UseProgram)(SLGLuint) = nullptr;
    SLGLint (*GetUniformLocation)(SLGLuint, const SLGLchar*) = nullptr;
    void (*Uniform1f)(SLGLint, SLGLfloat) = nullptr;
    void (*Uniform2f)(SLGLint, SLGLfloat, SLGLfloat) = nullptr;
    void (*Uniform3f)(SLGLint, SLGLfloat, SLGLfloat, SLGLfloat) = nullptr;
    void (*Uniform4f)(SLGLint, SLGLfloat, SLGLfloat, SLGLfloat, SLGLfloat) = nullptr;
    void (*Uniform1i)(SLGLint, SLGLint) = nullptr;
    void (*Uniform1fv)(SLGLint, SLGLsizei, const SLGLfloat*) = nullptr;
    void (*Uniform2fv)(SLGLint, SLGLsizei, const SLGLfloat*) = nullptr;
    void (*Uniform3fv)(SLGLint, SLGLsizei, const SLGLfloat*) = nullptr;
    void (*GetActiveUniform)(SLGLuint, SLGLuint, SLGLsizei, SLGLsizei*, SLGLint*,
                             SLGLenum*, SLGLchar*) = nullptr;
    void (*UniformMatrix4fv)(SLGLint, SLGLsizei, unsigned char, const SLGLfloat*) = nullptr;
    // vertex arrays
    void (*GenVertexArrays)(SLGLsizei, SLGLuint*) = nullptr;
    void (*BindVertexArray)(SLGLuint) = nullptr;
    void (*DeleteVertexArrays)(SLGLsizei, const SLGLuint*) = nullptr;
    // framebuffers
    void (*GenFramebuffers)(SLGLsizei, SLGLuint*) = nullptr;
    void (*BindFramebuffer)(SLGLenum, SLGLuint) = nullptr;
    void (*FramebufferTexture2D)(SLGLenum, SLGLenum, SLGLenum, SLGLuint, SLGLint) = nullptr;
    void (*DeleteFramebuffers)(SLGLsizei, const SLGLuint*) = nullptr;
    SLGLenum (*CheckFramebufferStatus)(SLGLenum) = nullptr;
    void (*DrawBuffers)(SLGLsizei, const SLGLenum*) = nullptr;
    void (*ReadBuffer)(SLGLenum) = nullptr;
    // textures / fixed pipeline state (also fetched through the loader, so we
    // never rely on these being directly linked)
    void (*GenTextures)(SLGLsizei, SLGLuint*) = nullptr;
    void (*BindTexture)(SLGLenum, SLGLuint) = nullptr;
    void (*ActiveTexture)(SLGLenum) = nullptr;
    void (*TexImage2D)(SLGLenum, SLGLint, SLGLint, SLGLsizei, SLGLsizei, SLGLint,
                       SLGLenum, SLGLenum, const void*) = nullptr;
    void (*TexSubImage2D)(SLGLenum, SLGLint, SLGLint, SLGLint, SLGLsizei, SLGLsizei,
                          SLGLenum, SLGLenum, const void*) = nullptr;
    void (*TexParameteri)(SLGLenum, SLGLenum, SLGLint) = nullptr;
    void (*DeleteTextures)(SLGLsizei, const SLGLuint*) = nullptr;
    void (*ReadPixels)(SLGLint, SLGLint, SLGLsizei, SLGLsizei, SLGLenum, SLGLenum, void*) = nullptr;
    void (*Viewport)(SLGLint, SLGLint, SLGLsizei, SLGLsizei) = nullptr;
    void (*DrawArrays)(SLGLenum, SLGLint, SLGLsizei) = nullptr;
    void (*Clear)(SLGLenum) = nullptr;
    void (*ClearColor)(SLGLfloat, SLGLfloat, SLGLfloat, SLGLfloat) = nullptr;
    void (*GetIntegerv)(SLGLenum, SLGLint*) = nullptr;
    void (*GetFloatv)(SLGLenum, SLGLfloat*) = nullptr;
    void (*Enable)(SLGLenum) = nullptr;
    void (*Disable)(SLGLenum) = nullptr;
    unsigned char (*IsEnabled)(SLGLenum) = nullptr;
    // buffers (SSBO)
    void (*GenBuffers)(SLGLsizei, SLGLuint*) = nullptr;
    void (*BindBuffer)(SLGLenum, SLGLuint) = nullptr;
    void (*BufferData)(SLGLenum, SLGLsizeiptr, const void*, SLGLenum) = nullptr;
    void (*BufferSubData)(SLGLenum, SLGLintptr, SLGLsizeiptr, const void*) = nullptr;
    void (*BindBufferBase)(SLGLenum, SLGLuint, SLGLuint) = nullptr;
    void (*GetBufferSubData)(SLGLenum, SLGLintptr, SLGLsizeiptr, void*) = nullptr;
    void (*DeleteBuffers)(SLGLsizei, const SLGLuint*) = nullptr;
    void (*ClearBufferData)(SLGLenum, SLGLint, SLGLenum, SLGLenum, const void*) = nullptr;
    void (*MemoryBarrier)(SLGLenum) = nullptr;
    const unsigned char* (*GetStringi)(SLGLenum, SLGLuint) = nullptr;

    bool ok = false;          // every *required* entry point resolved
    int major = 0, minor = 0; // context version, for the #version we emit
    bool storage_ext = false; // storage buffers as an extension, on a context older than 4.3
    int max_units = 16;       // fragment texture units (GL 3.3 guarantees 16)
};

template <class Fn>
bool loadOne(Fn& slot, const char* name, bool required) {
#if !defined(__APPLE__) && !defined(_WIN32)
    if (polyscope::render::engine && polyscope::render::engine->isHeadless())
        slot = reinterpret_cast<Fn>(linuxHeadlessProcAddress(name));
    else
#endif
        slot = reinterpret_cast<Fn>(glfwGetProcAddress(name));
    if (!slot && required)
        spdlog::error("[shader] could not resolve GL entry point {}", name);
    return slot != nullptr;
}

GL& gl() {
    static GL g;
    static bool tried = false;
    if (tried)
        return g;
    tried = true;
    bool ok = true;
    // L is required, LO is optional and guarded at every call site
#ifdef __EMSCRIPTEN__
#define L(fn, name) g.fn = reinterpret_cast<decltype(g.fn)>(&gl##fn) // linked in, nothing to look up
#define LO(fn, name) ((void)0)
#else
#define L(fn, name) ok &= loadOne(g.fn, name, true)
#define LO(fn, name) loadOne(g.fn, name, false)
#endif
    L(CreateShader, "glCreateShader");
    L(ShaderSource, "glShaderSource");
    L(CompileShader, "glCompileShader");
    L(GetShaderiv, "glGetShaderiv");
    L(GetShaderInfoLog, "glGetShaderInfoLog");
    L(DeleteShader, "glDeleteShader");
    L(CreateProgram, "glCreateProgram");
    L(AttachShader, "glAttachShader");
    L(LinkProgram, "glLinkProgram");
    L(GetProgramiv, "glGetProgramiv");
    L(GetProgramInfoLog, "glGetProgramInfoLog");
    L(DeleteProgram, "glDeleteProgram");
    L(UseProgram, "glUseProgram");
    L(GetUniformLocation, "glGetUniformLocation");
    L(Uniform1f, "glUniform1f");
    L(Uniform2f, "glUniform2f");
    L(Uniform3f, "glUniform3f");
    L(Uniform4f, "glUniform4f");
    L(Uniform1i, "glUniform1i");
    L(Uniform1fv, "glUniform1fv");
    L(Uniform2fv, "glUniform2fv");
    L(Uniform3fv, "glUniform3fv");
    L(GetActiveUniform, "glGetActiveUniform");
    L(UniformMatrix4fv, "glUniformMatrix4fv");
    L(GenVertexArrays, "glGenVertexArrays");
    L(BindVertexArray, "glBindVertexArray");
    L(DeleteVertexArrays, "glDeleteVertexArrays");
    L(GenFramebuffers, "glGenFramebuffers");
    L(BindFramebuffer, "glBindFramebuffer");
    L(FramebufferTexture2D, "glFramebufferTexture2D");
    L(DeleteFramebuffers, "glDeleteFramebuffers");
    L(CheckFramebufferStatus, "glCheckFramebufferStatus");
    L(DrawBuffers, "glDrawBuffers");
    L(ReadBuffer, "glReadBuffer");
    L(GenTextures, "glGenTextures");
    L(BindTexture, "glBindTexture");
    L(ActiveTexture, "glActiveTexture");
    L(TexImage2D, "glTexImage2D");
    L(TexSubImage2D, "glTexSubImage2D");
    L(TexParameteri, "glTexParameteri");
    L(DeleteTextures, "glDeleteTextures");
    L(ReadPixels, "glReadPixels");
    L(Viewport, "glViewport");
    L(DrawArrays, "glDrawArrays");
    L(Clear, "glClear");
    L(ClearColor, "glClearColor");
    L(GetIntegerv, "glGetIntegerv");
    L(GetFloatv, "glGetFloatv");
    L(Enable, "glEnable");
    L(Disable, "glDisable");
    L(IsEnabled, "glIsEnabled");
    L(GenBuffers, "glGenBuffers");
    L(BindBuffer, "glBindBuffer");
    L(BufferData, "glBufferData");
    L(BufferSubData, "glBufferSubData");
    L(BindBufferBase, "glBindBufferBase");
#ifndef __EMSCRIPTEN__ // only serves the SSBOs, which WebGL has not
    L(GetBufferSubData, "glGetBufferSubData");
#endif
    L(DeleteBuffers, "glDeleteBuffers");
    // 4.3 like the SSBOs it serves, absent on an older context
    LO(ClearBufferData, "glClearBufferData");
    LO(MemoryBarrier, "glMemoryBarrier"); // GL 4.2, absent on 3.3 and 4.1
    LO(GetStringi, "glGetStringi");
#undef LO
#undef L
    g.ok = ok;
    if (ok) {
        g.GetIntegerv(SL_MAJOR_VERSION, &g.major);
        g.GetIntegerv(SL_MINOR_VERSION, &g.minor);
        SLGLint units = 0;
        g.GetIntegerv(SL_MAX_TEXTURE_IMAGE_UNITS, &units);
        if (units > 0)
            g.max_units = int(units);
        SLGLint extensions = 0;
        if (g.GetStringi)
            g.GetIntegerv(SL_NUM_EXTENSIONS, &extensions);
        for (SLGLint i = 0; i < extensions; i++) {
            const auto* name = reinterpret_cast<const char*>(g.GetStringi(SL_EXTENSIONS, SLGLuint(i)));
            if (name && std::string(name) == "GL_ARB_shader_storage_buffer_object")
                g.storage_ext = true;
        }
    }
    return g;
}

bool has430() {
    auto& g = gl();
    return g.major > 4 || (g.major == 4 && g.minor >= 3);
}

// GLSL version the prelude declares. polyscope asks for a 3.3 core context.
// NVIDIA gives exactly 3.3, Mesa a newer one, and macOS stops at 4.1.
// Storage buffers are in 430, and in an extension that most 3.3 contexts have.
// The two other extensions give binding = N and the 4.0 conversions from int to uint.
const char* versionLine() {
    if (has430())
        return "#version 430 core\n";
    if (gl().storage_ext)
        return "#version 330 core\n"
               "#extension GL_ARB_shader_storage_buffer_object : enable\n"
               "#ifdef GL_ARB_shading_language_420pack\n"
               "#extension GL_ARB_shading_language_420pack : enable\n"
               "#endif\n"
               "#ifdef GL_ARB_gpu_shader5\n"
               "#extension GL_ARB_gpu_shader5 : enable\n"
               "#endif\n";
    return "#version 330 core\n";
}

// a fullscreen triangle, no vertex buffer needed (versionLine() prepended at
// compile time)
const char* kVertexBody = R"glsl(
void main() {
    vec2 v[3] = vec2[3](vec2(-1.0,-1.0), vec2(3.0,-1.0), vec2(-1.0,3.0));
    gl_Position = vec4(v[gl_VertexID], 0.0, 1.0);
}
)glsl";

// Everything here is core 3.3; 430 is used only when the context offers it
// (see versionLine()), letting shaders declare SSBOs.
const char* kFragPreludeBody = R"glsl(
uniform vec2  iResolution;   // render target size, in pixels
uniform float iAspect;       // iResolution.x / iResolution.y
uniform float iTime;         // seconds since the primitive appeared
uniform float iTimeDelta;    // seconds since last frame
uniform int   iFrame;        // frames this shader has rendered
uniform float iFrameRate;    // frames per second (smoothed)
// the primitive's TimeObject, field for field, under its own C++ names
uniform float from_begin;             // seconds since the slideshow started
uniform float from_action;            // seconds since the last slide change
uniform float inner_time;             // seconds since this primitive appeared (= iTime)
uniform float delta_time;             // seconds since last frame (= iTimeDelta)
uniform int   absolute_frame_number;  // current slide index in the deck
uniform int   relative_frame_number;  // slides elapsed since this shader appeared
uniform float transition_parameter;   // 0 -> 1 across the current intro / outro
uniform float slide_progress;         // 0 -> 1 across the whole slide change
// polyscope's camera. iScreenRect is this shader's rect in the slide (x, y,
// w, h, ImGui display units, y down), letting a fragment map back to a pixel.
uniform mat4  iView;         // world -> camera
uniform mat4  iViewInv;      // camera -> world
uniform mat4  iProj;         // camera -> clip
uniform mat4  iProjInv;      // clip -> camera
uniform vec3  iCamPos;       // camera position, world space
uniform float iCamFov;       // vertical field of view, degrees
uniform vec4  iScreenRect;   // this shader's rectangle in the slide
uniform vec2  iWindowSize;   // the slide, same units as iScreenRect
uniform vec4  iCanvasInWindow; // the slide's origin in the real window (xy) and the window's size (zw)
uniform sampler2D iSceneDepth;    // polyscope's depth buffer for the 3D scene
uniform float iSceneDepthValid;   // 1.0 when iSceneDepth holds a rendered scene
uniform vec2  iSceneDepthSize;    // its resolution, in framebuffer pixels
uniform vec4  iMouse;        // xy = cursor (px, y up); zw = last click, z<0 when not pressed
uniform vec2  iMouseNorm;    // cursor in 0..1 across the rect, y up
uniform float iHovered;      // 1.0 while the cursor is over the rect, else 0.0
uniform vec4  iDate;         // year, month(1-12), day(1-31), seconds since midnight
uniform vec4  iBackground;   // the slide background colour, blended across slide changes
// the shader's own world space, declared from C++ with setView/bindView.
// Defaults to (0,0) and 1, which makes iWorld() the y-normalised uv.
uniform vec2  iViewCenter;   // world point at the middle of the rect
uniform vec2  iViewHalf;     // half of the rect's extent, in world units. The
                             //   scalar setView fills x from the aspect ratio
uniform sampler2D iChannel0; // texture inputs, image, another shader, or
uniform sampler2D iChannel1; //   this shader's previous frame (feedback).
uniform sampler2D iChannel2; //   sample with texture(iChannelN, uv).
uniform sampler2D iChannel3;
uniform vec3  iChannelResolution[4]; // (width, height, 1) of each channel
layout(location = 0) out vec4 fragColor;  // output 0 (MRT: add location=1,2,...)
// the TimeObject's continuous queries, under the same names
float slidePosition() {
    return float(absolute_frame_number) - 1.0 + slide_progress;
}
// the TimeObject's keyframe queries, same names, taking a KF_<name> constant
int shownFrame() { return absolute_frame_number; }
// a skipped keyframe is below -2, same encoding as TimeObject::skippedBefore
bool kfSkipped(int kf) { return kf <= -3; }
int  kfFirst(int kf) { return kfSkipped(kf) ? -3 - kf : kf; }
bool afterKeyframe (int kf) { return kfFirst(kf) >= 0 && shownFrame() >= kfFirst(kf); }
bool beforeKeyframe(int kf) { return kfFirst(kf) >= 0 && shownFrame() <  kfFirst(kf); }
bool atKeyframe    (int kf) { return kf >= 0 && shownFrame() == kf; }
const int keyframe_unreached = -(1 << 24);
int  slidesSinceKeyframe(int kf) {
    if (kfFirst(kf) < 0) return keyframe_unreached;
    int n = shownFrame() - kfFirst(kf);
    return kfSkipped(kf) && n >= 0 ? n + 1 : n;
}
// the trapezoid duringKeyframe is built from, in slide position
float kfWindow(float p, float a, float b, bool sequential) {
    float k = sequential ? 2.0 : 1.0;
    float rise = clamp(k*(p - a) + 1.0, 0.0, 1.0);
    float fall = clamp(k*(b - p) + 1.0, 0.0, 1.0);
    return smoothstep(0.0, 1.0, min(rise, fall));
}
float duringKeyframe(int kf, bool sequential) {
    if (kf < 0) return 0.0;
    return kfWindow(slidePosition(), float(kf), float(kf), sequential);
}
float duringKeyframe(int kf) { return duringKeyframe(kf, false); }
float duringKeyframe(int a, int b, bool sequential) {
    if (kfFirst(a) < 0 || kfFirst(b) < 0) return 0.0;
    // doubled, so a skipped keyframe sits between two slides
    if (2*kfFirst(b) - int(kfSkipped(b)) < 2*kfFirst(a) - int(kfSkipped(a))) {
        int c = a; a = b; b = c;
    }
    int first = kfFirst(a), last = kfFirst(b) - int(kfSkipped(b));
    if (last < first) return 0.0;
    return kfWindow(slidePosition(), float(first), float(last), sequential);
}
float duringKeyframe(int a, int b) { return duringKeyframe(a, b, false); }
// rises the same as duringKeyframe(kf) but never falls back
float sinceKeyframe(int kf, bool sequential) {
    kf = kfFirst(kf);
    if (kf < 0) return 0.0;
    float k = sequential ? 2.0 : 1.0;
    return smoothstep(0.0, 1.0, clamp(k*(slidePosition() - float(kf)) + 1.0, 0.0, 1.0));
}
float sinceKeyframe(int kf) { return sinceKeyframe(kf, false); }
// This fragment in world coordinates, and the world size of one pixel. The
// only definition of the mapping. Shader::worldToScreen inverts exactly this,
// so a label placed at a world point cannot drift from what is drawn.
vec2  iWorld() { return iViewCenter + 2.0*(gl_FragCoord.xy - 0.5*iResolution)/iResolution * iViewHalf; }
// one pixel in world units. iPixel() is the vertical one, a plot with two
// scales wants both.
vec2  iPixelXY() { return 2.0*iViewHalf/iResolution; }
float iPixel() { return iPixelXY().y; }
// this pixel across the rect, 0 to 1 with y up, and the same centred on the
// middle and normalised by height, so x carries the aspect and a distance from
// the centre means the same in both directions
vec2 iUV()  { return gl_FragCoord.xy / iResolution; }
vec2 iUVc() { return 2.0*(gl_FragCoord.xy - 0.5*iResolution)/iResolution.y; }
)glsl";

// A keyframe reaches a shader as its slide index, substituted into the source
// wherever a query names it. Nothing is published under the keyframe's own
// name, so a deck cannot collide with anything the shader declares.
//

// far enough ahead that from_begin minus it clamps to 0. A real arrival can be
// negative, so a negative marker would not do
constexpr float kSlideUnreached = 1e30f;

// how long iSlideTime has to be. Never 0, an empty array will not compile
int keyframeSlideCount() {
    int max_slide = -1;
    if (TimeObject::keyframes)
        for (const auto& [name, slide] : *TimeObject::keyframes)
            max_slide = std::max(max_slide, TimeObject::firstSlide(slide));
    return std::max(max_slide + 1, 1);
}

std::string keyframeDefines() {
    // when each slide was reached, which the frame number cannot give
    const int n = keyframeSlideCount();
    std::string out;
    out += "const int iSlideCount = " + std::to_string(n) + ";\n";
    out += "uniform float iSlideTime[" + std::to_string(n) + "];\n";
    out += "float secondsSinceKeyframe(int kf) {\n"
           "    kf = kfFirst(kf);\n"
           "    if (kf < 0 || kf >= iSlideCount) return 0.0;\n"
           // clamped, NVIDIA rejects an unknown keyframe's constant index even in dead code
           "    return max(from_begin - iSlideTime[clamp(kf, 0, iSlideCount - 1)], 0.0);\n"
           "}\n";
    return out;
}

const char* kKeyframeFns[] = {
    "afterKeyframe",
    "beforeKeyframe",
    "atKeyframe",
    "slidesSinceKeyframe",
    "secondsSinceKeyframe",
    "duringKeyframe",
    "sinceKeyframe",
    // the keyframe helpers of <slide.glsl>
    "fadeInAt",
    "fadeInAtSmooth",
    "onceAt",
    "betweenKeyframes",
    "stageAfter",
    "stageAfterSmooth",
};

bool identChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

bool isKeyframeFn(const std::string& id) {
    for (const char* f : kKeyframeFns)
        if (id == f) return true;
    return false;
}

// -2 for a name the deck does not have, which is what C++ answers with, so
// every query on it stays false
int keyframeIndexFor(const std::string& name, const std::string& where) {
    if (TimeObject::keyframes) {
        auto it = TimeObject::keyframes->find(name);
        if (it != TimeObject::keyframes->end())
            return it->second;
    }
    static std::set<std::string> warned;
    if (warned.insert(where + "\n" + name).second) {
        std::string known;
        if (TimeObject::keyframes)
            for (const auto& [n, slide] : *TimeObject::keyframes)
                known += (known.empty() ? "" : ", ") + n;
        spdlog::error("[shader] {} : unknown keyframe \"{}\", the deck has {}",
                      where, name, known.empty() ? "none" : known);
    }
    return -2;
}

// GLSL has no string type, so a keyframe query naming one is rewritten to its
// slide index before the compile. A string literal is illegal in GLSL, so no
// valid shader can be harmed by this. Comments are skipped so one written in
// prose survives. Substitution stays on its own line, which keeps every
// compile error pointing where it did.
void rewriteKeyframeNames(std::string& src, const std::string& where) {
    std::string out;
    out.reserve(src.size());
    std::size_t i = 0, n = src.size();
    int args = 0; // paren depth inside a keyframe call, 0 when outside one
    while (i < n) {
        if (src[i] == '/' && i + 1 < n && src[i + 1] == '/') {
            std::size_t e = src.find('\n', i);
            if (e == std::string::npos) e = n;
            out += src.substr(i, e - i);
            i = e;
            continue;
        }
        if (src[i] == '/' && i + 1 < n && src[i + 1] == '*') {
            std::size_t e = src.find("*/", i + 2);
            e = (e == std::string::npos) ? n : e + 2;
            out += src.substr(i, e - i);
            i = e;
            continue;
        }
        if (args > 0) {
            if (src[i] == '"') {
                std::size_t e = src.find('"', i + 1);
                if (e == std::string::npos) {
                    out += src.substr(i);
                    i = n;
                    break;
                }
                out += std::to_string(keyframeIndexFor(src.substr(i + 1, e - i - 1), where));
                i = e + 1;
                continue;
            }
            if (src[i] == '(')
                args++;
            else if (src[i] == ')')
                args--;
            out += src[i++];
            continue;
        }
        if (identChar(src[i])) {
            std::size_t j = i;
            while (j < n && identChar(src[j]))
                j++;
            std::size_t k = j;
            while (k < n && std::isspace((unsigned char)src[k]))
                k++;
            const bool call = k < n && src[k] == '(' && isKeyframeFn(src.substr(i, j - i));
            out += src.substr(i, (call ? k + 1 : j) - i);
            i = call ? k + 1 : j;
            if (call) args = 1;
            continue;
        }
        out += src[i++];
    }
    src.swap(out);
}

// what a shader was built against. The names are not emitted any more, but
// their indices are baked into its source, so a move still invalidates it
std::string keyframeSignature() {
    std::string out = std::to_string(keyframeSlideCount()) + ";";
    if (TimeObject::keyframes)
        for (const auto& [name, slide] : *TimeObject::keyframes)
            out += name + "=" + std::to_string(slide) + ";";
    return out;
}

// source string 0 is the shader's own file; #include'd files get 1, 2, ...
const char* kLineReset = "#line 1 0\n";

// #include "other.frag" or <other.frag>, plain textual inclusion, resolved
// against the including file then the project data path. Each included file
// gets its own source-string index, tracked via "#line n idx" so diagnostics
// point at the right line; "#pragma once" is honoured and stripped.
struct IncludeExpansion {
    std::string source;
    std::vector<std::pair<std::string, std::filesystem::file_time_type>> deps;
    std::vector<std::string> units; // source-string index -> file
    std::set<std::string> once;     // files that asked not to be re-expanded
    std::string errors;             // a bad #include fails the compile, not only the log
};

bool readWholeFile(const std::string& file, std::string& out) {
    std::ifstream f(file);
    if (!f.is_open())
        return false;
    std::stringstream b;
    b << f.rdbuf();
    out = b.str();
    return true;
}

std::vector<std::string> splitLines(const std::string& src) {
    std::vector<std::string> lines;
    size_t i = 0;
    while (true) {
        size_t e = src.find('\n', i);
        if (e == std::string::npos) {
            lines.push_back(src.substr(i));
            break;
        }
        lines.push_back(src.substr(i, e - i));
        i = e + 1;
    }
    return lines;
}

// the file an #include resolves to, or "". <file> is the shader stdlib,
// "file" is the deck's own, falling back to the stdlib.
std::string resolveInclude(const std::string& target, const path& dir, bool bank_only) {
    std::error_code ec;
    auto tryPath = [&ec](const path& p) -> std::string {
        if (!std::filesystem::exists(p, ec))
            return {};
        formatPath(std::filesystem::absolute(p)); // only so --export_web sees the file
        return p.string();
    };
    if (path(target).is_absolute())
        return tryPath(target);
    if (!bank_only) {
        if (auto p = tryPath(dir / target); !p.empty())
            return p;
        if (auto p = tryPath(formatPath(target)); !p.empty())
            return p;
    }
    return tryPath(path(Options::ShaderPath) / target);
}

// "#include "x"" -> x, "" if the line is not a well-formed include.
// `bank_only` reports the <angle-bracket> form.
std::string parseIncludeTarget(const std::string& rest, const std::string& where, int line,
                               bool& bank_only) {
    bank_only = false;
    size_t i = 0;
    while (i < rest.size() && (rest[i] == ' ' || rest[i] == '\t'))
        ++i;
    if (i >= rest.size() || (rest[i] != '"' && rest[i] != '<')) {
        spdlog::error("[shader] {}:{}: #include expects \"file\" or <file>", where, line);
        return "";
    }
    bank_only = (rest[i] == '<');
    const char close = bank_only ? '>' : '"';
    size_t end = rest.find(close, i + 1);
    if (end == std::string::npos) {
        spdlog::error("[shader] {}:{}: unterminated #include", where, line);
        return "";
    }
    return rest.substr(i + 1, end - i - 1);
}

void expandInto(const std::string& src, const path& dir, const std::string& self,
                int unit, std::vector<std::string>& stack, IncludeExpansion& X, int depth) {
    static constexpr int kMaxDepth = 32;
    const auto lines = splitLines(src);
    for (size_t k = 0; k < lines.size(); ++k) {
        const std::string& line = lines[k];
        size_t j = 0;
        while (j < line.size() && (line[j] == ' ' || line[j] == '\t'))
            ++j;

        if (line.compare(j, 12, "#pragma once") == 0) {
            X.once.insert(self);
            X.source += "\n"; // keep the parent's line numbering
            continue;
        }
        if (line.compare(j, 8, "#include") != 0) {
            X.source += line;
            X.source += "\n";
            continue;
        }

        // a blank line stands in for every include we do not expand, so the
        // parent's numbering survives without an extra #line directive
        X.source += "\n";
        bool bank_only = false;
        const std::string target =
            parseIncludeTarget(line.substr(j + 8), self, int(k) + 1, bank_only);
        if (target.empty()) {
            X.errors += self + ":" + std::to_string(k + 1) + ": malformed #include\n";
            continue;
        }
        const std::string file = resolveInclude(target, dir, bank_only);
        if (file.empty()) {
            spdlog::error("[shader] {}:{}: cannot find #include {} (stdlib is {})",
                          self, k + 1,
                          bank_only ? "<" + target + ">" : "\"" + target + "\"",
                          Options::ShaderPath);
            X.errors += self + ":" + std::to_string(k + 1) + ": cannot find #include " + (bank_only ? "<" + target + ">" : "\"" + target + "\"") + "\n";
            continue;
        }
        std::error_code ec;
        std::string canon = std::filesystem::weakly_canonical(file, ec).string();
        if (ec || canon.empty())
            canon = file;

        if (X.once.count(canon))
            continue; // already pulled in, and asked to be once
        if (std::find(stack.begin(), stack.end(), canon) != stack.end()) {
            spdlog::error("[shader] {}:{}: circular #include of \"{}\"", self, k + 1, target);
            X.errors += self + ":" + std::to_string(k + 1) + ": circular #include of \"" + target + "\"\n";
            continue;
        }
        if (depth >= kMaxDepth) {
            spdlog::error("[shader] #include nested deeper than {} levels, giving up "
                          "at \"{}\"",
                          kMaxDepth, target);
            X.errors += "#include nested too deep at \"" + target + "\"\n";
            continue;
        }
        std::string content;
        if (!readWholeFile(canon, content)) {
            spdlog::error("[shader] could not read #include \"{}\"", canon);
            X.errors += "could not read #include \"" + canon + "\"\n";
            continue;
        }

        const int sub = int(X.units.size());
        X.units.push_back(canon);
        auto stamp = std::filesystem::last_write_time(canon, ec);
        if (!ec)
            X.deps.emplace_back(canon, stamp);

        X.source += "#line 1 " + std::to_string(sub) + "\n";
        stack.push_back(canon);
        expandInto(content, path(canon).parent_path(), canon, sub, stack, X, depth + 1);
        stack.pop_back();
        // resume the parent, on the line after the #include
        X.source += "#line " + std::to_string(k + 2) + " " + std::to_string(unit) + "\n";
    }
}

IncludeExpansion expandIncludes(const std::string& src, const path& dir,
                                const std::string& self) {
    IncludeExpansion X;
    X.units.push_back(self);
    std::vector<std::string> stack{self};
    expandInto(src, dir, self, 0, stack, X, 0);
    return X;
}

// true if the source has a genuine "#version" directive, first token on a
// line, so a comment mentioning the word does not drop the prelude.
bool hasVersionDirective(const std::string& src) {
    const size_t n = src.size();
    bool in_block = false; // inside a /* ... */
    bool in_line = false;  // inside a // ..., until the newline
    bool fresh = true;     // nothing but blanks/comments since the last newline
    for (size_t i = 0; i < n; ++i) {
        const char c = src[i];
        if (c == '\n') {
            in_line = false;
            fresh = true;
            continue;
        }
        if (in_line) continue;
        if (in_block) { // a "#version" in here is just prose
            if (c == '*' && i + 1 < n && src[i + 1] == '/') {
                in_block = false;
                ++i;
            }
            continue;
        }
        if (c == '/' && i + 1 < n) {
            // the spec lets comments precede a real directive
            if (src[i + 1] == '/') {
                in_line = true;
                ++i;
                continue;
            }
            if (src[i + 1] == '*') {
                in_block = true;
                ++i;
                continue;
            }
        }
        if (c == ' ' || c == '\t' || c == '\r') continue;
        if (fresh && src.compare(i, 8, "#version") == 0)
            return true;
        fresh = false; // a real token opened this line
    }
    return false;
}

SLGLuint compileStage(SLGLenum type, const std::string& src, const char* label,
                      std::string* log_out = nullptr) {
    auto& g = gl();
    SLGLuint s = g.CreateShader(type);
#ifdef __EMSCRIPTEN__
    const std::string es = webglsl::toES(src);
    const SLGLchar* p = es.c_str();
#else
    const SLGLchar* p = src.c_str();
#endif
    g.ShaderSource(s, 1, &p, nullptr);
    g.CompileShader(s);
    SLGLint ok = 0;
    g.GetShaderiv(s, SL_COMPILE_STATUS, &ok);
    if (!ok) {
        SLGLint len = 0;
        g.GetShaderiv(s, SL_INFO_LOG_LENGTH, &len);
        std::string log(std::max(len, 1), '\0');
        g.GetShaderInfoLog(s, len, nullptr, log.data());
        // surfaced to the terminal so a live shader edit that fails to compile
        // is visible immediately (the slide keeps the last good program)
        if (label)
            fprintf(stderr, "[shader] %s compile failed:\n%s\n", label, log.c_str());
        if (log_out) *log_out = log;
        g.DeleteShader(s);
        return 0;
    }
    return s;
}

#ifndef __EMSCRIPTEN__
// WebGL is stricter than desktop GL, so --export_web also compiles each shader by its rules
void checkForWeb(const std::string& frag, const std::string& name, const std::vector<std::string>& units) {
    static const bool able = compileStage(SL_FRAGMENT_SHADER, webglsl::toES("void main() {}"), nullptr) != 0;
    if (!able) {
        Options::WebProblems.insert("this graphics driver cannot check the shaders for a browser, look at each in the page");
        return;
    }
    const std::string es = webglsl::toES(frag);
    std::string log;
    if (const SLGLuint s = compileStage(SL_FRAGMENT_SHADER, es, nullptr, &log))
        gl().DeleteShader(s);
    else
        for (size_t u = 0; units.size() > 1 && u < units.size(); ++u)
            log += "[" + std::to_string(u) + "] " + units[u] + "\n";
    // drivers let this one through
    if (std::regex_search(es, std::regex(R"(\bfragColor\s*\[\s*[A-Za-z_])")))
        log += "fragColor[i] needs a constant i, fill a local vec4 and copy it at the end\n";
    if (!log.empty())
        Options::WebProblems.insert("shader " + name + "\n" + log);
}
#endif

// load an image file into a GL texture (flipped to y-up, so texture(iChannelN,
// uv) with uv.y=0 samples the bottom row, like ShaderToy)
SLGLuint loadImageTexture(const std::string& file, SLGLenum filter, SLGLenum wrap,
                          int& w, int& h) {
    auto& g = gl();
    if (!g.ok)
        return 0;
    int comp = 0;
    stbi_set_flip_vertically_on_load(1);
    unsigned char* px = stbi_load(file.c_str(), &w, &h, &comp, 4);
    stbi_set_flip_vertically_on_load(0); // restore the global (shared with Image)
    if (!px)
        throw std::runtime_error("[shader] cannot load texture image \"" + file + "\"");
    SLGLint prev_tex = 0;
    g.GetIntegerv(SL_TEXTURE_BINDING_2D, &prev_tex);
    SLGLuint tex = 0;
    g.GenTextures(1, &tex);
    g.BindTexture(SL_TEXTURE_2D, tex);
    g.TexImage2D(SL_TEXTURE_2D, 0, SL_RGBA, w, h, 0, SL_RGBA, SL_UNSIGNED_BYTE, px);
    g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_MIN_FILTER, SLGLint(filter));
    g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_MAG_FILTER, SLGLint(filter));
    g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_WRAP_S, SLGLint(wrap));
    g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_WRAP_T, SLGLint(wrap));
    g.BindTexture(SL_TEXTURE_2D, SLGLuint(prev_tex));
    stbi_image_free(px);
    return tex;
}

} // namespace

void Shader::setFragmentSource(std::string src) {
    fragment_src = std::move(src);
    needs_recompile = true;
}

void Shader::setFragmentFile(const path& file) {
    source_path = file;
    from_file = true;
    reloadFromFile();
}

void Shader::registerLive() {
    if (std::find(all_shaders.begin(), all_shaders.end(), this) == all_shaders.end())
        all_shaders.push_back(this);
}

ShaderPtr Shader::Add(const std::string& fragment_source, int w, int h) {
    auto s = NewPrimitive<Shader>();
    s->setFragmentSource(fragment_source);
    s->registerLive();
    if (w > 0 && h > 0)
        s->setResolution(w, h);
    return s;
}

ShaderPtr Shader::FromFile(const path& file, int w, int h) {
    // once the project path is known a missing file is a mistake, only earlier is it retried
    if (std::error_code ec; !Options::ProjectDataPath.empty() && !std::filesystem::is_regular_file(formatPath(file), ec))
        ReloadErrors::missingFile(formatPath(file), "[shader] cannot open \"" + formatPath(file) + "\"");
    auto s = NewPrimitive<Shader>();
    s->source_path = file;
    s->from_file = true;
    s->reloadFromFile();
    all_shaders.push_back(s.get());
    if (w > 0 && h > 0)
        s->setResolution(w, h);
    return s;
}

void Shader::reloadFromFile() {
    // resolved per call, a shader built before deck init has no project path yet
    source_file = formatPath(source_path);
    std::ifstream f(source_file);
    if (!f.is_open()) {
        // retried by HotReloadIfModified, so a project path set after this
        // shader was built (or a file written later) still comes up
        load_failed = true;
        // before the deck is initialised the path cannot be resolved yet, so
        // that first miss is expected, stay quiet until then
        if (!load_error_reported && !Options::ProjectDataPath.empty()) {
            spdlog::error("[shader] could not open {}", source_file.string());
            ReloadErrors::report(source_file, "shader", "could not open " + source_file.string());
            load_error_reported = true;
        }
        fragment_src = "void main(){ fragColor = vec4(1,0,1,1); }"; // loud magenta
    } else {
        std::stringstream buf;
        buf << f.rdbuf();
        fragment_src = buf.str();
        load_failed = false;
        if (load_error_reported) { // we complained, so say it is back
            spdlog::info("[shader] loaded {}", source_file.string());
            ReloadErrors::clear(source_file, "shader");
            load_error_reported = false;
        }
    }
    needs_recompile = true;
    std::error_code ec;
    auto t = std::filesystem::last_write_time(source_file, ec);
    if (!ec)
        last_modified = t;
}

Shader::~Shader() {
    // not freed here, a Shader can outlive the context and the driver reclaims
    auto ia = std::find(all_shaders.begin(), all_shaders.end(), this);
    if (ia != all_shaders.end())
        all_shaders.erase(ia);

    if (wants_scene_depth) {
        --scene_depth_users;
        applySceneDepthMode();
    }
}

void Shader::releaseGL() {
    auto& g = gl();
    if (g.ok) {
        for (auto& [name, t] : textures)
            if (t.kind == Texture::Kind::Image && t.image_tex)
                g.DeleteTextures(1, &t.image_tex);
        for (auto& T : buf) {
            for (auto& tex : T.tex)
                if (tex)
                    g.DeleteTextures(1, &tex);
            if (T.fbo)
                g.DeleteFramebuffers(1, &T.fbo);
        }
        // a buffer shared with another shader is not freed here
        for (auto& [binding, b] : ssbos)
            if (b && b.use_count() == 1 && b->id)
                g.DeleteBuffers(1, &b->id);
        if (program)
            g.DeleteProgram(program);
        if (vao)
            g.DeleteVertexArrays(1, &vao);
    }
    textures.clear();
    ssbos.clear();
    buf[0] = buf[1] = Target{};
    program = vao = 0;
    gl_ready = compiled = false;
    needs_recompile = true;
}

// Does this source use the scene-depth API? Whole identifiers only, blind to
// comments, and scanned on the shader's own text (not the expanded #include
// tree) so that merely including <camera.glsl> does not switch this on deck-wide.
bool Shader::referencesSceneDepth(const std::string& src) {
    static const char* kNames[] = {
        "iSceneDepth",
        "iSceneDepthValid",
        "iSceneDepthSize",
        "sceneDepthHere",
        "visibleOverScene",
        "sceneEyeDistance",
        "sceneClearance",
        "sceneOcclusion",
        "sceneWorldPos",
    };
    auto ident = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };

    // strip comments first, so a mention in prose does not count
    std::string code;
    code.reserve(src.size());
    for (std::size_t i = 0; i < src.size(); ++i) {
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n')
                ++i;
            code.push_back('\n');
        } else if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/'))
                ++i;
            ++i;
            code.push_back(' ');
        } else {
            code.push_back(src[i]);
        }
    }

    for (const char* n : kNames) {
        const std::size_t len = std::strlen(n);
        for (std::size_t p = code.find(n); p != std::string::npos;
             p = code.find(n, p + 1)) {
            const bool left = p > 0 && ident(code[p - 1]);
            const bool right = p + len < code.size() && ident(code[p + len]);
            if (!left && !right)
                return true;
        }
    }
    return false;
}

// polyscope's depth peeling clears its buffer at the top of every peel pass,
// so a multi-pass frame leaves only the last peeled layer. Pinning to one
// pass keeps the true depth of the nearest surface. Only the ordering of several
// transparent layers is lost.
void Shader::applySceneDepthMode() {
    if (scene_depth_users > 0) {
        if (saved_peel_passes < 0)
            saved_peel_passes = polyscope::options::transparencyRenderPasses;
        polyscope::options::transparencyRenderPasses = 1;
    } else if (saved_peel_passes >= 0) {
        polyscope::options::transparencyRenderPasses = saved_peel_passes;
        saved_peel_passes = -1;
    }
}

void Shader::useSceneDepth(bool on) {
    if (on == wants_scene_depth)
        return;
    wants_scene_depth = on;
    scene_depth_users += on ? 1 : -1;
    applySceneDepthMode();
}

void Shader::setResolution(int w, int h) {
    explicit_resolution = true;
    if (w == res_x && h == res_y)
        return;
    res_x = std::max(1, w);
    res_y = std::max(1, h);
    gl_ready = false; // force the texture/fbo to be recreated at the new size
}

// uniforms
void Shader::set(const std::string& n, float v) {
    uniforms[n] = [v](int l, const TimeObject&) { gl().Uniform1f(l, v); };
}
void Shader::set(const std::string& n, int v) {
    uniforms[n] = [v](int l, const TimeObject&) { gl().Uniform1i(l, v); };
}
void Shader::set(const std::string& n, const vec2& v) {
    float a = float(v(0)), b = float(v(1));
    uniforms[n] = [a, b](int l, const TimeObject&) { gl().Uniform2f(l, a, b); };
}
void Shader::set(const std::string& n, const vec& v) {
    float a = float(v(0)), b = float(v(1)), c = float(v(2));
    uniforms[n] = [a, b, c](int l, const TimeObject&) { gl().Uniform3f(l, a, b, c); };
}
void Shader::set(const std::string& n, const RGBA& v) {
    ImVec4 c = v.Value;
    uniforms[n] = [c](int l, const TimeObject&) { gl().Uniform4f(l, c.x, c.y, c.z, c.w); };
}

void Shader::bindF(const std::string& n, std::function<float(const TimeObject&)> f) {
    uniforms[n] = [f](int l, const TimeObject& t) { gl().Uniform1f(l, f(t)); };
}
void Shader::bindDynamic(const std::string& n, std::function<int(scalar*)> f) {
    bindDynamic(n, [f](const TimeObject&, scalar* v) { return f(v); });
}

void Shader::bindDynamic(const std::string& n, std::function<int(const TimeObject&, scalar*)> f) {
    uniforms[n] = [f](int loc, const TimeObject& t) {
        scalar v[4] = {0, 0, 0, 0};
        auto& g = gl();
        switch (f(t, v)) {
        case 1:
            g.Uniform1f(loc, float(v[0]));
            break;
        case 2:
            g.Uniform2f(loc, float(v[0]), float(v[1]));
            break;
        case 3:
            g.Uniform3f(loc, float(v[0]), float(v[1]), float(v[2]));
            break;
        case 4:
            g.Uniform4f(loc, float(v[0]), float(v[1]), float(v[2]), float(v[3]));
            break;
        default:
            break;
        }
    };
}

int Shader::uniformLocation(const std::string& name) {
    auto it = user_uniform_loc.find(name);
    if (it == user_uniform_loc.end())
        it = user_uniform_loc.emplace(
                                 name, gl().GetUniformLocation(program, name.c_str()))
                 .first;
    return it->second;
}

// arrays are reported as "name[0]", and their size is the declared length
int Shader::arrayCapacity(const std::string& name) {
    auto it = array_capacity.find(name);
    if (it != array_capacity.end())
        return it->second;

    auto& g = gl();
    SLGLint count = 0, max_len = 0;
    g.GetProgramiv(program, SL_ACTIVE_UNIFORMS, &count);
    g.GetProgramiv(program, SL_ACTIVE_UNIFORM_MAX_LENGTH, &max_len);
    std::vector<char> buf(std::max(max_len, 1) + 1, 0);

    int cap = 0;
    for (SLGLint i = 0; i < count && cap == 0; i++) {
        SLGLsizei len = 0;
        SLGLint size = 0;
        SLGLenum type = 0;
        g.GetActiveUniform(program, SLGLuint(i), SLGLsizei(buf.size()), &len, &size, &type,
                           buf.data());
        std::string u(buf.data(), len > 0 ? std::size_t(len) : 0);
        auto bracket = u.find('[');
        if (bracket != std::string::npos)
            u.resize(bracket);
        if (u == name)
            cap = size;
    }
    array_capacity[name] = cap;
    return cap;
}

void Shader::uploadArray(const std::string& name, int loc, const float* v, int count, int comps) {
    const int cap = arrayCapacity(name);
    if (cap > 0 && count > cap) {
        if (array_overflow_said.insert(name).second)
            spdlog::warn("[shader] {} : \"{}\" is declared [{}], {} values given, the rest is "
                         "dropped",
                         source_file.empty() ? std::string("shader")
                                             : source_file.filename().string(),
                         name, cap, count);
        count = cap;
    }
    auto& g = gl();
    switch (comps) {
    case 1:
        g.Uniform1fv(loc, count, v);
        break;
    case 2:
        g.Uniform2fv(loc, count, v);
        break;
    case 3:
        g.Uniform3fv(loc, count, v);
        break;
    default:
        return;
    }
    if (int l = uniformLocation(name + "_count"); l >= 0)
        g.Uniform1i(l, count);
}

// flattens whatever the caller holds into the float buffer GL wants
template <class T>
static std::vector<float> flattenArray(const std::vector<T>& v, int comps) {
    std::vector<float> out(v.size() * std::size_t(comps));
    for (std::size_t i = 0; i < v.size(); i++)
        for (int c = 0; c < comps; c++)
            out[i * std::size_t(comps) + std::size_t(c)] = float(v[i](c));
    return out;
}

void Shader::setArray(const std::string& n, std::vector<float> data, int comps) {
    const int count = comps > 0 ? int(data.size()) / comps : 0;
    uniforms[n] = [this, n, data = std::move(data), count, comps](int l, const TimeObject&) {
        uploadArray(n, l, data.data(), count, comps);
    };
}

void Shader::set(const std::string& n, const std::vector<float>& v) { setArray(n, v, 1); }
void Shader::set(const std::string& n, const std::vector<vec2>& v) { setArray(n, flattenArray(v, 2), 2); }
void Shader::set(const std::string& n, const std::vector<vec>& v) { setArray(n, flattenArray(v, 3), 3); }

void Shader::bindArray(const std::string& n, std::function<std::vector<float>()> f) {
    uniforms[n] = [this, n, f](int l, const TimeObject&) {
        auto v = f();
        uploadArray(n, l, v.data(), int(v.size()), 1);
    };
}

void Shader::bindArray(const std::string& n, std::function<std::vector<vec2>()> f) {
    uniforms[n] = [this, n, f](int l, const TimeObject&) {
        auto v = flattenArray(f(), 2);
        uploadArray(n, l, v.data(), int(v.size()) / 2, 2);
    };
}

void Shader::bindArray(const std::string& n, std::function<std::vector<vec>()> f) {
    uniforms[n] = [this, n, f](int l, const TimeObject&) {
        auto v = flattenArray(f(), 3);
        uploadArray(n, l, v.data(), int(v.size()) / 3, 3);
    };
}

void Shader::bind(const std::string& name) {
    // said once, and only after the first frame, nothing is published before it
    auto said = std::make_shared<bool>(false);
    std::string where = source_file.empty() ? std::string("shader")
                                            : source_file.filename().string();
    bindDynamic(name, [name, where, said](scalar* v) {
        auto val = Snippet::get(name);
        if (!val.valid() && Snippet::ready() && !*said) {
            *said = true;
            spdlog::error("[shader] {} : uniform \"{}\" has no snippet variable or parameter "
                          "of that name, nothing is uploaded",
                          where, name);
        }
        for (int i = 0; i < val.n; i++)
            v[i] = val.v[i];
        return val.n;
    });
}

void Shader::bind(std::initializer_list<const char*> names) {
    for (const char* n : names)
        bind(std::string(n));
}

void Shader::bindInt(const std::string& n, std::function<int()> f) {
    uniforms[n] = [f](int l, const TimeObject&) { gl().Uniform1i(l, f()); };
}
void Shader::bindInt(const std::string& n, std::function<int(const TimeObject&)> f) {
    uniforms[n] = [f](int l, const TimeObject& t) { gl().Uniform1i(l, f(t)); };
}
void Shader::bindV2(const std::string& n, std::function<vec2(const TimeObject&)> f) {
    uniforms[n] = [f](int l, const TimeObject& t) { auto v=f(t); gl().Uniform2f(l, float(v(0)), float(v(1))); };
}
void Shader::bindV3(const std::string& n, std::function<vec(const TimeObject&)> f) {
    uniforms[n] = [f](int l, const TimeObject& t) { auto v=f(t); gl().Uniform3f(l, float(v(0)), float(v(1)), float(v(2))); };
}
void Shader::bindV4(const std::string& n, std::function<RGBA(const TimeObject&)> f) {
    uniforms[n] = [f](int l, const TimeObject& t) { ImVec4 c=f(t).Value; gl().Uniform4f(l, c.x, c.y, c.z, c.w); };
}

// textures & buffers
// the four ShaderToy channels are textures under a reserved name. Out of range
// gives "", which every entry point below ignores.
std::string Shader::ChannelName(int i) {
    if (i < 0 || i >= kChannels)
        return "";
    return "iChannel" + std::to_string(i);
}

// every rebind goes through here, overwriting an owned entry would leak it
void Shader::releaseTexture(const std::string& name) {
    auto it = textures.find(name);
    if (it == textures.end())
        return;
    auto& g = gl();
    if (g.ok && it->second.kind == Texture::Kind::Image && it->second.image_tex)
        g.DeleteTextures(1, &it->second.image_tex);
    textures.erase(it);
    refreshFeedback();
}

// dropping the last self-sampling texture also drops the need for a ping-pong
// target, and adding one creates it.
void Shader::refreshFeedback() {
    bool self = false;
    for (auto& [n, t] : textures)
        if (t.kind == Texture::Kind::Self) self = true;
    if (self != feedback) {
        feedback = self;
        gl_ready = false; // the second target appears / disappears
    }
}

void Shader::setTexture(const std::string& name, const path& image_file, Filter f, Wrap w) {
    if (name.empty()) return;
    const std::string file = formatPath(image_file);
    if (std::error_code ec; !std::filesystem::is_regular_file(file, ec))
        throw std::runtime_error("[shader] texture \"" + name + "\" : no image at \"" + file + "\"");

    // already holding exactly this, keep it rather than decoding the file again
    auto it = textures.find(name);
    if (it != textures.end() && it->second.kind == Texture::Kind::Image &&
        it->second.image_tex && it->second.comps == 0 &&
        it->second.file == file && it->second.filter == f && it->second.wrap == w)
        return;

    const SLGLenum filt = (f == Filter::Nearest) ? SL_NEAREST : SL_LINEAR;
    const SLGLenum wr = (w == Wrap::Repeat) ? SL_REPEAT : SL_CLAMP_TO_EDGE;
    int iw = 0, ih = 0;
    SLGLuint tex = loadImageTexture(file, filt, wr, iw, ih);

    releaseTexture(name);
    Texture& t = textures[name];
    t.kind = Texture::Kind::Image;
    t.image_tex = tex;
    t.w = iw;
    t.h = ih;
    t.file = file;
    t.filter = f;
    t.wrap = w;
    markLegacyChannel(name, t);
}

void Shader::setTexture(const std::string& name, const ShaderPtr& src, int attachment) {
    if (name.empty() || !src) return;
    // reading and writing one texture in a pass is what ping-pong is for
    if (src.get() == this) {
        setTextureSelf(name, attachment);
        return;
    }
    releaseTexture(name);
    Texture& t = textures[name];
    t.kind = Texture::Kind::ShaderOut;
    t.src = src;
    t.attachment = std::max(0, std::min(attachment, kMaxTargets - 1));
    markLegacyChannel(name, t);
}

void Shader::setTextureSelf(const std::string& name, int attachment) {
    if (name.empty()) return;
    releaseTexture(name);
    Texture& t = textures[name];
    t.kind = Texture::Kind::Self;
    t.attachment = std::max(0, std::min(attachment, kMaxTargets - 1));
    markLegacyChannel(name, t);
    refreshFeedback();
}

void Shader::clearTexture(const std::string& name) {
    releaseTexture(name);
}

void Shader::clearTextures() {
    while (!textures.empty())
        releaseTexture(textures.begin()->first);
}

void Shader::retainTextures(const std::vector<std::string>& names) {
    std::vector<std::string> drop;
    for (auto& [name, t] : textures)
        // file-backed only, the others were set from code this never saw
        if (t.kind == Texture::Kind::Image && !t.file.empty() &&
            std::find(names.begin(), names.end(), name) == names.end())
            drop.push_back(name);
    for (const auto& name : drop)
        releaseTexture(name);
}

// "iChannel2" -> 2, so the bind loop knows to also fill iChannelResolution[2].
// Only these four reserved names carry it. A named texture reports its size
// through <name>_size instead.
void Shader::markLegacyChannel(const std::string& name, Texture& t) {
    t.legacy_channel = -1;
    for (int i = 0; i < kChannels; ++i)
        if (name == ChannelName(i))
            t.legacy_channel = i;
}

void Shader::setFloatBuffer(bool on) {
    if (float_buffer == on) return;
    float_buffer = on;
    gl_ready = false;
}

void Shader::setFilter(Filter f) {
    self_filter = (f == Filter::Nearest) ? SL_NEAREST : SL_LINEAR;
    gl_ready = false;
}

void Shader::setWrap(Wrap w) {
    self_wrap = (w == Wrap::Repeat) ? SL_REPEAT : SL_CLAMP_TO_EDGE;
    gl_ready = false;
}

void Shader::setHidden(bool on) { hidden = on; }

void Shader::setTargets(int n) {
    n = std::max(1, std::min(n, kMaxTargets));
    if (n == num_targets) return;
    num_targets = n;
    gl_ready = false; // rebuild the FBO(s) with the new attachment count
}

// data textures, CPU to GPU
void Shader::setTexture(const std::string& name, const float* data, int w, int h,
                        int comps, Filter f, Wrap wrapMode) {
    if (name.empty() || !data || w <= 0 || h <= 0)
        return;
    auto& g = gl();
    if (!g.ok)
        return;
    comps = std::max(1, std::min(4, comps));

    SLGLint internal;
    SLGLenum fmt;
    switch (comps) {
    case 1:
        internal = SLGLint(SL_R32F);
        fmt = SL_RED;
        break;
    case 2:
        internal = SLGLint(SL_RG32F);
        fmt = SL_RG;
        break;
    case 3:
        internal = SLGLint(SL_RGB32F);
        fmt = SL_RGB;
        break;
    default:
        internal = SLGLint(SL_RGBA32F);
        fmt = SL_RGBA;
        break;
    }
    const SLGLenum filter = (f == Filter::Nearest) ? SL_NEAREST : SL_LINEAR;
    const SLGLenum wrap = (wrapMode == Wrap::Repeat) ? SL_REPEAT : SL_CLAMP_TO_EDGE;

    SLGLint prev_tex = 0;
    g.GetIntegerv(SL_TEXTURE_BINDING_2D, &prev_tex);

    // reuse the texture (update in place) when nothing about its layout changed
    auto it = textures.find(name);
    const bool reuse = (it != textures.end() &&
                        it->second.kind == Texture::Kind::Image && it->second.image_tex &&
                        it->second.comps == comps && it->second.w == w && it->second.h == h);
    if (reuse) {
        g.BindTexture(SL_TEXTURE_2D, it->second.image_tex);
        g.TexSubImage2D(SL_TEXTURE_2D, 0, 0, 0, w, h, fmt, SL_FLOAT, data);
    } else {
        releaseTexture(name);
        Texture& c = textures[name];
        c.kind = Texture::Kind::Image;
        g.GenTextures(1, &c.image_tex);
        g.BindTexture(SL_TEXTURE_2D, c.image_tex);
        g.TexImage2D(SL_TEXTURE_2D, 0, internal, w, h, 0, fmt, SL_FLOAT, data);
        g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_MIN_FILTER, SLGLint(filter));
        g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_MAG_FILTER, SLGLint(filter));
        g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_WRAP_S, SLGLint(wrap));
        g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_WRAP_T, SLGLint(wrap));
        c.w = w;
        c.h = h;
        c.comps = comps;
        c.filter = f;
        c.wrap = wrapMode;
        markLegacyChannel(name, c);
    }
    g.BindTexture(SL_TEXTURE_2D, SLGLuint(prev_tex));
}

// readback, GPU to CPU
bool Shader::readback(std::vector<float>& out, int attachment) const {
    auto& g = gl();
    if (!g.ok || !compiled || !buf[cur].fbo ||
        attachment < 0 || attachment >= num_targets || !buf[cur].tex[attachment])
        return false;
    out.resize(size_t(res_x) * size_t(res_y) * 4);
    SLGLint prev_fbo = 0;
    g.GetIntegerv(SL_FRAMEBUFFER_BINDING, &prev_fbo);
    g.BindFramebuffer(SL_FRAMEBUFFER, buf[cur].fbo);
    g.ReadBuffer(SL_COLOR_ATTACHMENT0 + attachment);
    g.ReadPixels(0, 0, res_x, res_y, SL_RGBA, SL_FLOAT, out.data());
    g.BindFramebuffer(SL_FRAMEBUFFER, SLGLuint(prev_fbo));
    return true;
}

RGBA Shader::readbackMean(int attachment) const {
    std::vector<float> px;
    if (!readback(px, attachment) || px.empty())
        return RGBA(0.f, 0.f, 0.f, 0.f);
    double r = 0, gg = 0, b = 0, a = 0;
    const size_t n = px.size() / 4;
    for (size_t k = 0; k < n; ++k) {
        r += px[4 * k];
        gg += px[4 * k + 1];
        b += px[4 * k + 2];
        a += px[4 * k + 3];
    }
    return RGBA(float(r / n), float(gg / n), float(b / n), float(a / n));
}

RGBA Shader::readbackPixel(int x, int y, int attachment) const {
    auto& g = gl();
    if (!g.ok || !compiled || !buf[cur].fbo ||
        attachment < 0 || attachment >= num_targets || !buf[cur].tex[attachment] ||
        x < 0 || y < 0 || x >= res_x || y >= res_y)
        return RGBA(0.f, 0.f, 0.f, 0.f);
    float p[4] = {0, 0, 0, 0};
    SLGLint prev_fbo = 0;
    g.GetIntegerv(SL_FRAMEBUFFER_BINDING, &prev_fbo);
    g.BindFramebuffer(SL_FRAMEBUFFER, buf[cur].fbo);
    g.ReadBuffer(SL_COLOR_ATTACHMENT0 + attachment);
    g.ReadPixels(x, y, 1, 1, SL_RGBA, SL_FLOAT, p);
    g.BindFramebuffer(SL_FRAMEBUFFER, SLGLuint(prev_fbo));
    return RGBA(p[0], p[1], p[2], p[3]);
}

// shader storage buffers
void Shader::setBuffer(int binding, const void* data, std::size_t bytes) {
    auto& g = gl();
    if (!g.ok || binding < 0 || bytes == 0)
        return;
    StorageBufferPtr& sb = ssbos[binding];
    if (!sb)
        sb = std::make_shared<StorageBuffer>();
    if (!sb->id)
        g.GenBuffers(1, &sb->id);
    g.BindBuffer(SL_SHADER_STORAGE_BUFFER, sb->id);
    if (sb->bytes == bytes && data) {
        g.BufferSubData(SL_SHADER_STORAGE_BUFFER, 0, SLGLsizeiptr(bytes), data);
    } else {
        g.BufferData(SL_SHADER_STORAGE_BUFFER, SLGLsizeiptr(bytes), data, SL_DYNAMIC_DRAW);
        sb->bytes = bytes;
    }
    g.BindBuffer(SL_SHADER_STORAGE_BUFFER, 0);
}

void Shader::allocBuffer(int binding, std::size_t bytes) {
    if (bytes == 0)
        return;
    std::vector<unsigned char> zeros(bytes, 0);
    setBuffer(binding, zeros.data(), bytes);
}

bool Shader::readBuffer(int binding, void* dst, std::size_t bytes) const {
    auto& g = gl();
    auto it = ssbos.find(binding);
    if (!g.ok || it == ssbos.end() || !it->second || !it->second->id ||
        bytes == 0 || !dst || !g.GetBufferSubData)
        return false;
    bytes = std::min(bytes, it->second->bytes);
    g.BindBuffer(SL_SHADER_STORAGE_BUFFER, it->second->id);
    g.GetBufferSubData(SL_SHADER_STORAGE_BUFFER, 0, SLGLsizeiptr(bytes), dst);
    g.BindBuffer(SL_SHADER_STORAGE_BUFFER, 0);
    return true;
}

void Shader::clearBufferData(int binding, unsigned int value) {
    auto& g = gl();
    auto it = ssbos.find(binding);
    if (!g.ok || !g.ClearBufferData || it == ssbos.end() ||
        !it->second || !it->second->id)
        return;
    // R32UI over the whole range, every accumulator this serves is a 32-bit word
    g.BindBuffer(SL_SHADER_STORAGE_BUFFER, it->second->id);
    g.ClearBufferData(SL_SHADER_STORAGE_BUFFER, SLGLint(SL_R32UI),
                      SL_RED_INTEGER, SL_UNSIGNED_INT, &value);
    g.BindBuffer(SL_SHADER_STORAGE_BUFFER, 0);
}

void Shader::shareBuffer(int binding, const ShaderPtr& src, int src_binding) {
    if (binding < 0 || !src || src.get() == this)
        return;
    auto it = src->ssbos.find(src_binding);
    if (it == src->ssbos.end() || !it->second) {
        spdlog::warn("[shader] shareBuffer : the source has no buffer at binding {}"
                     " (set it before sharing it)",
                     src_binding);
        return;
    }
    ssbos[binding] = it->second; // one buffer, two binding points
}

void Shader::clearBuffer(int binding) {
    auto it = ssbos.find(binding);
    if (it == ssbos.end())
        return;
    // Only the last holder frees it, and only while a context is alive. This
    // mirrors ~Shader, which leaves its GL objects to the driver rather than
    // risk deleting a name in a context that is already gone.
    auto& g = gl();
    if (g.ok && it->second && it->second.use_count() == 1 && it->second->id)
        g.DeleteBuffers(1, &it->second->id);
    ssbos.erase(it);
}

// GL resources
void Shader::ensureResources() {
    if (gl_ready)
        return;
    auto& g = gl();
    if (!g.ok)
        return;

    if (!vao)
        g.GenVertexArrays(1, &vao);

    // the caller captures GL state after this runs, so restore the viewport here
    SLGLint prev_fbo = 0, prev_tex = 0, prev_vp[4] = {0, 0, 0, 0};
    SLGLfloat prev_clear[4] = {0, 0, 0, 0};
    g.GetIntegerv(SL_FRAMEBUFFER_BINDING, &prev_fbo);
    g.GetIntegerv(SL_TEXTURE_BINDING_2D, &prev_tex);
    g.GetIntegerv(SL_VIEWPORT, prev_vp);
    g.GetFloatv(SL_COLOR_CLEAR_VALUE, prev_clear);

    // one target for a plain shader, two for a feedback (ping-pong) shader.
    // Each target's FBO stays attached to its own texture, so ping-pong is
    // just a swap of which one we read / write.
    const int n = feedback ? 2 : 1;
    const SLGLint internal = float_buffer ? SLGLint(SL_RGBA32F) : SLGLint(SL_RGBA);
    const SLGLenum type = float_buffer ? SL_FLOAT : SL_UNSIGNED_BYTE;

    const int nt = std::max(1, std::min(num_targets, kMaxTargets));
    SLGLenum draw_bufs[kMaxTargets];
    for (int a = 0; a < nt; ++a)
        draw_bufs[a] = SL_COLOR_ATTACHMENT0 + a;

    for (int b = 0; b < n; ++b) {
        Target& T = buf[b];
        if (!T.fbo)
            g.GenFramebuffers(1, &T.fbo);
        g.BindFramebuffer(SL_FRAMEBUFFER, T.fbo);

        // (re)create one texture per color attachment
        for (int a = 0; a < kMaxTargets; ++a) {
            if (a < nt) {
                if (T.tex[a]) g.DeleteTextures(1, &T.tex[a]);
                g.GenTextures(1, &T.tex[a]);
                g.BindTexture(SL_TEXTURE_2D, T.tex[a]);
                g.TexImage2D(SL_TEXTURE_2D, 0, internal, res_x, res_y, 0, SL_RGBA, type, nullptr);
                g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_MIN_FILTER, SLGLint(self_filter));
                g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_MAG_FILTER, SLGLint(self_filter));
                g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_WRAP_S, SLGLint(self_wrap));
                g.TexParameteri(SL_TEXTURE_2D, SL_TEXTURE_WRAP_T, SLGLint(self_wrap));
                g.FramebufferTexture2D(SL_FRAMEBUFFER, SL_COLOR_ATTACHMENT0 + a,
                                       SL_TEXTURE_2D, T.tex[a], 0);
            } else if (T.tex[a]) { // shrinking, drop stale attachments
                g.DeleteTextures(1, &T.tex[a]);
                T.tex[a] = 0;
                g.FramebufferTexture2D(SL_FRAMEBUFFER, SL_COLOR_ATTACHMENT0 + a,
                                       SL_TEXTURE_2D, 0, 0);
            }
        }
        // this FBO writes to all nt attachments (state stored on the FBO)
        g.DrawBuffers(nt, draw_bufs);
        if (g.CheckFramebufferStatus(SL_FRAMEBUFFER) != SL_FRAMEBUFFER_COMPLETE)
            spdlog::error("[shader] framebuffer incomplete");
        // start every target cleared, so a feedback loop begins from zero
        g.Viewport(0, 0, res_x, res_y);
        g.ClearColor(0.f, 0.f, 0.f, 0.f);
        g.Clear(SL_COLOR_BUFFER_BIT);
    }

    g.BindTexture(SL_TEXTURE_2D, SLGLuint(prev_tex));
    g.BindFramebuffer(SL_FRAMEBUFFER, SLGLuint(prev_fbo));
    g.Viewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    g.ClearColor(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);

    cur = 0;
    gl_ready = true;
}

void Shader::recompile() {
    needs_recompile = false;
    auto& g = gl();
    if (!g.ok)
        return;

    // Inserts whatever the source includes. The files reached are recorded so the reload watches them too,
    // and the table from index to file lets a failed compile be traced back through the inclusion.
    const std::string self = from_file ? source_file.string() : "<inline>";
    const path base = from_file ? source_file.parent_path()
                                : path(Options::ProjectDataPath);
    auto X = expandIncludes(fragment_src, base, self);
    rewriteKeyframeNames(X.source, source_file.empty()
                                       ? std::string("shader")
                                       : source_file.filename().string());
    include_deps = std::move(X.deps);
    source_units = std::move(X.units);
    if (!X.errors.empty()) {
        if (from_file) ReloadErrors::report(source_file, "shader", X.errors);
        return; // keep the previous program, if any, so the slide stays up
    }
    // the driver has no clear message for this
    static const std::regex has_main(R"(\bmain\s*\()");
    if (!std::regex_search(X.source, has_main)) {
        const std::string msg = (from_file ? source_file.filename().string() : self) + " has no main() function";
        spdlog::error("[shader] {}", msg);
        if (from_file) ReloadErrors::report(source_file, "shader", msg);
        return;
    }

    // scanning the shader's own text misses a call inside an included helper,
    // which then needs useSceneDepth() from C++
    useSceneDepth(referencesSceneDepth(fragment_src));

    // A source with its own #version is complete. Otherwise the built-in prelude is added before it.
    // It looks for a real directive and not a substring, so a comment that mentions "#version" does not skip the prelude.
    const bool complete = hasVersionDirective(fragment_src);
    // keyframe defines come after the prelude (they may reference nothing) and
    // before the #line reset, so user line numbers in compile errors stay right
    const std::string body = complete
                                 ? X.source
                                 : (std::string(kFragPreludeBody) + keyframeDefines() + kLineReset + X.source);
    const std::string frag = complete ? body : versionLine() + body;

#ifndef __EMSCRIPTEN__
    if (!Options::WebExport.empty())
        checkForWeb(body, self, source_units); // without the desktop extensions
#endif

    // an SSBO shader fails to compile on a context without storage buffers
    // name the real cause before the confusing "unexpected buffer" error
    if (!complete && !has430() && !g.storage_ext &&
        fragment_src.find("std430") != std::string::npos)
        spdlog::error("[shader] this shader uses SSBOs (std430) but the GL context "
                      "is only {}.{} : shader storage buffers need 4.3, or the extension GL_ARB_shader_storage_buffer_object",
                      g.major, g.minor);

    SLGLuint vs = compileStage(SL_VERTEX_SHADER,
                               versionLine() + std::string(kVertexBody), "vertex");
    std::string log;
    SLGLuint fs = compileStage(SL_FRAGMENT_SHADER, frag, "fragment", &log);
    // GLSL reports "<source string>:<line>", so name the strings when there is
    // more than one of them
    if (!fs && source_units.size() > 1) {
        std::string table;
        for (size_t u = 0; u < source_units.size(); ++u)
            table += "\n  [" + std::to_string(u) + "] " + source_units[u];
        spdlog::error("[shader] source strings:{}", table);
        log += "source strings:" + table;
    }
    // the source and every header it reached, so the error shows on whichever is open
    auto reportTo = [&](const std::string& msg) {
        if (from_file) ReloadErrors::report(source_file, "shader", msg);
        for (const auto& [file, stamp] : include_deps)
            ReloadErrors::report(file, "shader", msg);
    };
    if (!vs || !fs) {
        if (vs) g.DeleteShader(vs);
        if (fs) g.DeleteShader(fs);
        reportTo(fs ? std::string("vertex stage failed, see the terminal") : log);
        return; // keep the previous program, if any, so the slide stays up
    }

    SLGLuint prog = g.CreateProgram();
    g.AttachShader(prog, vs);
    g.AttachShader(prog, fs);
    g.LinkProgram(prog);
    g.DeleteShader(vs);
    g.DeleteShader(fs);

    SLGLint ok = 0;
    g.GetProgramiv(prog, SL_LINK_STATUS, &ok);
    if (!ok) {
        SLGLint len = 0;
        g.GetProgramiv(prog, SL_INFO_LOG_LENGTH, &len);
        std::string log(std::max(len, 1), '\0');
        g.GetProgramInfoLog(prog, len, nullptr, log.data());
        spdlog::error("[shader] link failed:\n{}", log);
        reportTo("link failed:\n" + log);
        g.DeleteProgram(prog);
        return;
    }
    if (from_file) ReloadErrors::clear(source_file, "shader");
    for (const auto& [file, stamp] : include_deps)
        ReloadErrors::clear(file, "shader");

    if (program)
        g.DeleteProgram(program);
    program = prog;
    compiled = true;
    cacheUniformLocations();
}

// resolve every built-in name once, here, rather than once per frame. Only
// called after a link succeeds, a failed recompile keeps the previous locations
void Shader::cacheUniformLocations() {
    auto& g = gl();
    if (!g.ok || !program)
        return;
    auto L = [&](const char* n) { return g.GetUniformLocation(program, n); };

    uloc = BuiltinLocs{};
    uloc.iResolution = L("iResolution");
    uloc.iAspect = L("iAspect");
    uloc.iTime = L("iTime");
    uloc.iTimeDelta = L("iTimeDelta");
    uloc.iFrame = L("iFrame");
    uloc.iFrameRate = L("iFrameRate");

    uloc.from_begin = L("from_begin");
    uloc.from_action = L("from_action");
    uloc.inner_time = L("inner_time");
    uloc.delta_time = L("delta_time");
    uloc.absolute_frame_number = L("absolute_frame_number");
    uloc.relative_frame_number = L("relative_frame_number");
    uloc.transition_parameter = L("transition_parameter");
    uloc.slide_progress = L("slide_progress");
    uloc.iSlideTime = L("iSlideTime");

    uloc.iView = L("iView");
    uloc.iViewInv = L("iViewInv");
    uloc.iProj = L("iProj");
    uloc.iProjInv = L("iProjInv");
    uloc.iCamPos = L("iCamPos");
    uloc.iCamFov = L("iCamFov");
    uloc.iScreenRect = L("iScreenRect");
    uloc.iWindowSize = L("iWindowSize");
    uloc.iCanvasInWindow = L("iCanvasInWindow");
    uloc.iViewCenter = L("iViewCenter");
    uloc.iViewHalf = L("iViewHalf");

    uloc.iSceneDepth = L("iSceneDepth");
    uloc.iSceneDepthValid = L("iSceneDepthValid");
    uloc.iSceneDepthSize = L("iSceneDepthSize");

    uloc.iMouse = L("iMouse");
    uloc.iMouseNorm = L("iMouseNorm");
    uloc.iHovered = L("iHovered");
    uloc.iDate = L("iDate");
    uloc.iBackground = L("iBackground");

    // Only the ShaderToy resolution array is a fixed built-in.
    // The samplers are named at runtime and resolved for each texture below.
    for (int i = 0; i < kChannels; ++i) {
        const std::string res = "iChannelResolution[" + std::to_string(i) + "]";
        uloc.iChannelRes[i] = L(res.c_str());
    }

    // the new program knows nothing of the old one's locations
    for (auto& [name, t] : textures)
        t.loc_program = 0;

    user_uniform_loc.clear();
    array_capacity.clear();
    array_overflow_said.clear();
}

void Shader::setTexture(const std::string& name, const SnippetTexture::Spec& spec,
                        Filter f, Wrap wrap) {
    auto& e = snippet_textures[name];
    if (e.tex)
        e.tex->configure(spec);
    else
        e.tex = std::make_shared<SnippetTexture>(spec);
    e.filter = f;
    e.wrap = wrap;
}

void Shader::refreshSnippetTextures() {
    for (auto& [name, e] : snippet_textures) {
        if (!e.tex || !e.tex->update())
            continue;
        setTexture(name, e.tex->data(), e.tex->width(), e.tex->height(),
                   e.tex->components(), e.filter, e.wrap);
    }
}

void Shader::followCanvas() {
    if (explicit_resolution)
        return;
    const int w = std::max(1, int(Canvas::size().x)), h = std::max(1, int(Canvas::size().y));
    if (w == res_x && h == res_y)
        return;
    res_x = w;
    res_y = h;
    gl_ready = false; // recreated at the new size
}

void Shader::renderToTexture(const TimeObject& t, const StateInSlide& sis) {
    refreshSnippetTextures();
    followCanvas();
    ensureResources();
    if (needs_recompile)
        recompile();
    auto& g = gl();
    if (!g.ok || !program || !buf[0].fbo)
        return;

    // save the bits of GL state we are about to stomp, so polyscope's own frame
    // resumes untouched
    SLGLint prev_fbo = 0, prev_prog = 0, prev_vao = 0, prev_tex = 0, prev_vp[4] = {0, 0, 0, 0};
    SLGLfloat prev_clear[4] = {0, 0, 0, 0};
    const bool prev_depth = g.IsEnabled(SL_DEPTH_TEST) != 0;
    const bool prev_blend = g.IsEnabled(SL_BLEND) != 0;
    const bool prev_scissor = g.IsEnabled(SL_SCISSOR_TEST) != 0;
    g.GetFloatv(SL_COLOR_CLEAR_VALUE, prev_clear);
    g.GetIntegerv(SL_FRAMEBUFFER_BINDING, &prev_fbo);
    g.GetIntegerv(SL_CURRENT_PROGRAM, &prev_prog);
    g.GetIntegerv(SL_VERTEX_ARRAY_BINDING, &prev_vao);
    g.GetIntegerv(SL_TEXTURE_BINDING_2D, &prev_tex);
    g.GetIntegerv(SL_VIEWPORT, prev_vp);

    // ping-pong, read the current output and write the other target
    int read = cur;
    int write = feedback ? (1 - cur) : 0;

    g.BindFramebuffer(SL_FRAMEBUFFER, buf[write].fbo);
    g.Viewport(0, 0, res_x, res_y);
    g.Disable(SL_DEPTH_TEST);
    // This runs inside ImGui's pass, which leaves blending and a clip
    // rectangle switched on. Both are wrong for an offscreen pass, the
    // scissor would crop the target to whatever ImGui was drawing, and
    // blending would mix each fragment with what the target already held
    // instead of replacing it. That is invisible while fragColor.a is 1, and
    // silently corrupts anything -- a simulation's state, an MRT attachment --
    // that puts a real value in the alpha channel.
    g.Disable(SL_BLEND);
    g.Disable(SL_SCISSOR_TEST);
    g.UseProgram(program);
    g.BindVertexArray(vao);

    const BuiltinLocs& U = uloc;  // resolved at link time, not per frame
    SLGLuint scene_depth_tex = 0; // filled by the camera block, bound after
                                  // the textures (whose count fixes its unit)

    // built-in uniforms
    if (int l = U.iResolution; l >= 0) g.Uniform2f(l, float(res_x), float(res_y));
    if (int l = U.iAspect; l >= 0) g.Uniform1f(l, float(res_x) / std::max(float(res_y), 1.f));
    if (int l = U.iTime; l >= 0) g.Uniform1f(l, float(t.inner_time));
    if (int l = U.iTimeDelta; l >= 0) g.Uniform1f(l, float(t.delta_time));
    if (int l = U.iFrame; l >= 0) g.Uniform1i(l, frames_rendered);
    if (int l = U.iFrameRate; l >= 0) g.Uniform1f(l, ImGui::GetIO().Framerate);

    // the TimeObject, field for field. Its "frame" is a slide, iFrame is not
    if (int l = U.from_begin; l >= 0) g.Uniform1f(l, float(t.from_begin));
    if (int l = U.from_action; l >= 0) g.Uniform1f(l, float(t.from_action));
    if (int l = U.inner_time; l >= 0) g.Uniform1f(l, float(t.inner_time));
    if (int l = U.delta_time; l >= 0) g.Uniform1f(l, float(t.delta_time));
    if (int l = U.absolute_frame_number; l >= 0) g.Uniform1i(l, t.absolute_frame_number);
    if (int l = U.relative_frame_number; l >= 0) g.Uniform1i(l, t.relative_frame_number);
    if (int l = U.transition_parameter; l >= 0) g.Uniform1f(l, float(t.transition_parameter));
    if (int l = U.slide_progress; l >= 0) g.Uniform1f(l, float(t.slide_progress));
    // only uploaded to a shader that asks for it
    if (int l = U.iSlideTime; l >= 0) {
        const int n = keyframeSlideCount();
        std::vector<float> reached(std::size_t(n), kSlideUnreached);
        if (TimeObject::slide_times)
            for (const auto& [slide, sec] : *TimeObject::slide_times)
                if (slide >= 0 && slide < n) reached[std::size_t(slide)] = float(sec);
        g.Uniform1fv(l, n, reached.data());
    }

    // Latched rather than re-read by worldToScreen, since a label must land on
    // the view that was drawn even though the anchor resolves on another call.
    drawn_view_center = view_center ? view_center() : vec2::Zero();
    drawn_view_half = resolveViewHalf();
    // a half-extent of zero collapses every world point onto the centre, which
    // is a flat picture and stacked labels rather than anything readable
    if (view_half && !(std::abs(drawn_view_half(0)) > 1e-12 && std::abs(drawn_view_half(1)) > 1e-12) && !bad_view_reported) {
        bad_view_reported = true;
        spdlog::error("shader \"{}\" has a view half-extent of ({}, {}), so its world "
                      "space is degenerate; nothing declared it, or its name is misspelt",
                      source_path.string(), drawn_view_half(0), drawn_view_half(1));
    }
    if (int l = U.iViewCenter; l >= 0)
        g.Uniform2f(l, float(drawn_view_center(0)), float(drawn_view_center(1)));
    if (int l = U.iViewHalf; l >= 0)
        g.Uniform2f(l, float(drawn_view_half(0)), float(drawn_view_half(1)));

    // cursor mapped into the shader rect, in rect pixels with y up (ShaderToy).
    // Deferred renders run from an ImGui draw callback with an empty window
    // stack, so the rect is taken from record time, not read here.
    ImVec2 pmin, pmax;
    if (use_pending_rect) {
        pmin = pending_pmin;
        pmax = pending_pmax;
    } else
        screenRect(sis, pmin, pmax);
    const float w = pmax.x - pmin.x, h = pmax.y - pmin.y;
    const ImVec2 m = ImGui::GetIO().MousePos;
    const float u = (m.x - pmin.x) / std::max(w, 1.f); // 0..1, left -> right
    const float v = (m.y - pmin.y) / std::max(h, 1.f); // 0..1, top -> bottom
    const bool hovered = (u >= 0.f && u <= 1.f && v >= 0.f && v <= 1.f);
    const float mx = u * res_x; // rect pixels, y up
    const float my = (1.f - v) * res_y;

    // latch the position on the press frame, sign of iMouse.z holds the state
    const bool down = hovered && ImGui::IsMouseDown(0);
    if (down && !mouse_was_down) {
        last_click_x = mx;
        last_click_y = my;
    }
    mouse_was_down = down;

    if (int l = U.iMouse; l >= 0)
        g.Uniform4f(l, mx, my,
                    down ? last_click_x : -last_click_x,
                    down ? last_click_y : -last_click_y);
    if (int l = U.iMouseNorm; l >= 0) g.Uniform2f(l, u, 1.f - v);
    if (int l = U.iHovered; l >= 0) g.Uniform1f(l, hovered ? 1.f : 0.f);

    // polyscope's camera
    // uploaded whole, plus where this shader sits in the window, so a fragment
    // maps back to the screen pixel polyscope draws there. Inverses are done
    // here rather than per fragment.
    {
        const glm::mat4 V = polyscope::view::getCameraViewMatrix();
        // the slide is the shader's window, as the 2D parameters see it
        const glm::mat4 Pr = Canvas::canvasProjection();
        auto mat = [&](int l, const glm::mat4& M) {
            if (l >= 0)
                g.UniformMatrix4fv(l, 1, 0 /*no transpose : glm is column-major*/,
                                   &M[0][0]);
        };
        mat(U.iView, V);
        mat(U.iProj, Pr);
        // the inverses cost more than the upload, so only do them if wanted
        if (U.iViewInv >= 0) mat(U.iViewInv, glm::inverse(V));
        if (U.iProjInv >= 0) mat(U.iProjInv, glm::inverse(Pr));
        if (int l = U.iCamPos; l >= 0) {
            glm::vec3 c = polyscope::view::getCameraWorldPosition();
            g.Uniform3f(l, c.x, c.y, c.z);
        }
        if (int l = U.iCamFov; l >= 0)
            g.Uniform1f(l, Canvas::canvasFov());
        const ImVec2 co = Canvas::origin(), cs = Canvas::size();
        if (int l = U.iScreenRect; l >= 0)
            g.Uniform4f(l, pmin.x - co.x, pmin.y - co.y, w, h);
        if (int l = U.iWindowSize; l >= 0)
            g.Uniform2f(l, cs.x, cs.y);
        if (int l = U.iCanvasInWindow; l >= 0)
            g.Uniform4f(l, co.x, co.y, Canvas::windowSize().x, Canvas::windowSize().y);

        // polyscope's depth buffer, so a shader can be occluded by the 3D
        // scene instead of always drawing over it. Re-asserted every frame,
        // since the options panel can toggle it live.
        SLGLuint dtex = 0;
        int dw = 0, dh = 0;
        if (wants_scene_depth) {
            applySceneDepthMode();

            if (polyscope::render::engine && SceneBuffers::depth()) {
                auto& d = *SceneBuffers::depth();
                dtex = SLGLuint(d.getNativeBufferID());
                dw = int(d.getSizeX());
                dh = int(d.getSizeY());
            }
        }
        // the unit it goes on depends on how many textures are bound, which is
        // only known below, remembered here and bound after them
        scene_depth_tex = dtex;
        if (U.iSceneDepth >= 0 && dtex) {
            // a hidden shader cannot defer, so its depth is last frame's and
            // the redraw keeps that copy fresh
            polyscope::requestRedraw();
        }
        // usable, not merely present, mid-peel it holds the last peeled layer
        const bool depth_usable =
            dtex && (polyscope::options::transparencyMode != polyscope::TransparencyMode::Pretty || polyscope::options::transparencyRenderPasses <= 1);
        if (int l = U.iSceneDepthValid; l >= 0) g.Uniform1f(l, depth_usable ? 1.f : 0.f);
        if (int l = U.iSceneDepthSize; l >= 0) g.Uniform2f(l, float(dw), float(dh));
    }

    if (int l = U.iBackground; l >= 0) {
        const auto& bg = Canvas::background;
        g.Uniform4f(l, bg[0], bg[1], bg[2], bg[3]);
    }

    if (int l = U.iDate; l >= 0) {
        std::time_t tt = std::time(nullptr);
        std::tm lt{};
#if defined(_WIN32)
        localtime_s(&lt, &tt);
#else
        localtime_r(&tt, &lt);
#endif
        const float secs = lt.tm_hour * 3600.f + lt.tm_min * 60.f + lt.tm_sec;
        g.Uniform4f(l, float(lt.tm_year + 1900), float(lt.tm_mon + 1),
                    float(lt.tm_mday), secs);
    }
    // textures
    // each one resolves to a source (image, CPU data, another shader's output,
    // or our own previous frame) and gets a texture unit, handed out in name
    // order. Names arrive at runtime, so the sampler locations are resolved on
    // first use after a link and cached with the program they belong to.
    int unit = 0;
    const int unit_budget = std::max(1, g.max_units - 1); // one kept for depth
    for (auto& [name, c] : textures) {
        c.unit = -1; // a texture skipped this frame keeps no stale unit
        if (c.kind == Texture::Kind::Off)
            continue;
        if (c.loc_program != program) {
            c.sampler_loc = g.GetUniformLocation(program, name.c_str());
            c.size_loc = g.GetUniformLocation(program, (name + "_size").c_str());
            c.loc_program = program;
        }
        // an undeclared name costs nothing, dropping a sampler never breaks
        if (c.sampler_loc < 0 && c.legacy_channel < 0)
            continue;
        if (unit >= unit_budget) {
            static std::set<std::string> warned;
            if (warned.insert(name).second)
                spdlog::error("[shader] out of texture units ({} available) : "
                              "\"{}\" is not bound",
                              unit_budget, name);
            continue;
        }
        SLGLuint tex = 0;
        int cw = 0, ch = 0;
        switch (c.kind) {
        case Texture::Kind::Image:
            tex = c.image_tex;
            cw = c.w;
            ch = c.h;
            break;
        case Texture::Kind::ShaderOut:
            // the source may have been dropped since it was bound
            if (auto sp = c.src.lock()) {
                tex = sp->currentTexture(c.attachment);
                cw = sp->res_x;
                ch = sp->res_y;
            }
            break;
        case Texture::Kind::Self:
            tex = buf[read].tex[c.attachment];
            cw = res_x;
            ch = res_y;
            break;
        default:
            break;
        }
        if (!tex)
            continue;
        c.unit = unit++;
        g.ActiveTexture(SL_TEXTURE0 + c.unit);
        g.BindTexture(SL_TEXTURE_2D, tex);
        if (c.sampler_loc >= 0) g.Uniform1i(c.sampler_loc, c.unit);
        if (c.size_loc >= 0) g.Uniform2f(c.size_loc, float(cw), float(ch));
        // the four ShaderToy names also feed the resolution array they came with
        if (c.legacy_channel >= 0 && U.iChannelRes[c.legacy_channel] >= 0)
            g.Uniform3f(U.iChannelRes[c.legacy_channel], float(cw), float(ch), 1.f);
    }
    bound_units = unit;

    // polyscope's depth buffer, on the unit just past the textures
    scene_depth_unit = unit;
    if (int l = U.iSceneDepth; l >= 0 && scene_depth_unit < g.max_units) {
        g.ActiveTexture(SL_TEXTURE0 + scene_depth_unit);
        g.BindTexture(SL_TEXTURE_2D, scene_depth_tex);
        g.Uniform1i(l, scene_depth_unit);
        bound_scene_depth = true;
    }
    g.ActiveTexture(SL_TEXTURE0); // leave unit 0 active, as most code expects

    // storage buffers, bound to their explicit std430 binding points
    for (auto& [binding, sb] : ssbos)
        if (sb && sb->id)
            g.BindBufferBase(SL_SHADER_STORAGE_BUFFER, SLGLuint(binding), sb->id);

    // Every bound value is evaluated, used by the program or not, since a
    // closure is what declares a setting. GL ignores an upload to -1.
    for (auto& [name, setter] : uniforms)
        setter(uniformLocation(name), t);

    g.ClearColor(0.f, 0.f, 0.f, 0.f);
    for (int pass = 0; pass < passes_per_frame; ++pass) {
        // later passes read what the previous one wrote
        if (pass > 0) {
            read = cur;
            write = feedback ? (1 - cur) : 0;
            g.BindFramebuffer(SL_FRAMEBUFFER, buf[write].fbo);
            for (auto& [name, c] : textures)
                if (c.kind == Texture::Kind::Self && c.unit >= 0) {
                    g.ActiveTexture(SL_TEXTURE0 + c.unit);
                    g.BindTexture(SL_TEXTURE_2D, buf[read].tex[c.attachment]);
                }
            g.ActiveTexture(SL_TEXTURE0);
            if (int l = U.iFrame; l >= 0) g.Uniform1i(l, frames_rendered);
        }
        g.Clear(SL_COLOR_BUFFER_BIT);
        g.DrawArrays(SL_TRIANGLES, 0, 3);

        // make SSBO writes from this pass visible to the next pass, readBuffer() and next frame
        if (!ssbos.empty() && g.MemoryBarrier)
            g.MemoryBarrier(SL_SHADER_STORAGE_BARRIER_BIT);

        // the freshly written target becomes the current output
        cur = write;
        ++frames_rendered;
    }
    // release the binding points so we don't leak state into other draws
    for (auto& [binding, sb] : ssbos)
        g.BindBufferBase(SL_SHADER_STORAGE_BUFFER, SLGLuint(binding), 0);

    // restore. Only unit 0 was saved, so clear every unit we handed out
    if (bound_scene_depth) {
        g.ActiveTexture(SL_TEXTURE0 + scene_depth_unit);
        g.BindTexture(SL_TEXTURE_2D, 0);
        bound_scene_depth = false;
    }
    for (int i = bound_units - 1; i >= 1; --i) {
        g.ActiveTexture(SL_TEXTURE0 + i);
        g.BindTexture(SL_TEXTURE_2D, 0);
    }
    g.ActiveTexture(SL_TEXTURE0);
    g.UseProgram(SLGLuint(prev_prog));
    g.BindVertexArray(SLGLuint(prev_vao));
    g.BindTexture(SL_TEXTURE_2D, SLGLuint(prev_tex));
    g.BindFramebuffer(SL_FRAMEBUFFER, SLGLuint(prev_fbo));
    g.Viewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    g.ClearColor(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);
    // restored to what it was, the ImGui pass this runs in usually has it off
    if (prev_depth)
        g.Enable(SL_DEPTH_TEST);
    else
        g.Disable(SL_DEPTH_TEST);
    if (prev_blend)
        g.Enable(SL_BLEND);
    else
        g.Disable(SL_BLEND);
    if (prev_scissor)
        g.Enable(SL_SCISSOR_TEST);
    else
        g.Disable(SL_SCISSOR_TEST);
}

void Shader::screenRect(const StateInSlide& sis, ImVec2& pmin, ImVec2& pmax) const {
    const float scale = float(sis.getScale());
    const vec2 base = getSize();
    const ImVec2 size(float(base(0)) * scale, float(base(1)) * scale);
    const auto P = sis.getAbsolutePosition();
    pmin = ImVec2(P.x - size.x * 0.5f, P.y - size.y * 0.5f);
    pmax = ImVec2(pmin.x + size.x, pmin.y + size.y);

    // recorded here rather than at the blit, since this is the one place the
    // rect is defined, so what tracking inverts is what is drawn
    const ImVec2 W = Canvas::size();
    if (W.x > 0 && W.y > 0) {
        drawn_rect_min = Canvas::fromScreen(pmin);
        drawn_rect_max = Canvas::fromScreen(pmax);
        rect_recorded = true;
    }
}

// world space

void Shader::setView(const vec2& center, scalar half_height) {
    bindView([center] { return center; }, [half_height] { return half_height; });
}

void Shader::bindView(std::function<vec2()> center, std::function<scalar()> half_height) {
    view_center = center;
    view_half = [half_height] { return vec2(0, half_height ? half_height() : 1); };
    view_x_from_aspect = true; // x follows the render aspect, as it always has
}

void Shader::setView(const vec2& center, const vec2& half) {
    bindView([center] { return center; }, [half] { return half; });
}

void Shader::bindView(std::function<vec2()> center, std::function<vec2()> half) {
    view_center = center;
    view_half = half;
    view_x_from_aspect = false;
}

void Shader::setViewRect(const vec2& lo, const vec2& hi) {
    setView((lo + hi) * 0.5, (hi - lo) * 0.5);
}

void Shader::bindViewRect(std::function<std::pair<vec2, vec2>()> rect) {
    bindView([rect] { auto [lo, hi] = rect(); return vec2((lo + hi)*0.5); },
             [rect] { auto [lo, hi] = rect(); return vec2((hi - lo)*0.5); });
}

// The half-extent uploaded. A scalar view takes its width from the aspect.
vec2 Shader::resolveViewHalf() const {
    vec2 h = view_half ? view_half() : vec2(1, 1);
    if (view_x_from_aspect)
        h(0) = h(1) * scalar(res_x) / std::max(res_y, 1);
    return h;
}

vec2 Shader::worldToScreen(const vec2& w) const {
    vec2 lo = drawn_rect_min, hi = drawn_rect_max;
    if (!rect_recorded) {
        // never drawn, so assume where a centered placement would put it
        const vec2 s = getRelativeSize();
        lo = vec2(0.5 - s(0) * 0.5, 0.5 - s(1) * 0.5);
        hi = lo + s;
    }
    const vec2 mid = (lo + hi) * 0.5;
    if (std::abs(drawn_view_half(0)) < 1e-12 || std::abs(drawn_view_half(1)) < 1e-12)
        return mid;

    // exactly iWorld() inverted, per axis
    const vec2 n = (w - drawn_view_center).cwiseQuotient(drawn_view_half);
    const scalar u = 0.5 + n(0) * 0.5;
    const scalar v = 0.5 + n(1) * 0.5; // y up, like gl_FragCoord
    return vec2(lo(0) + u * (hi(0) - lo(0)),
                lo(1) + (1 - v) * (hi(1) - lo(1))); // y down, like anchors
}

vec2 Shader::screenToWorld(const vec2& s) const {
    vec2 lo = drawn_rect_min, hi = drawn_rect_max;
    if (!rect_recorded) {
        const vec2 sz = getRelativeSize();
        lo = vec2(0.5 - sz(0) * 0.5, 0.5 - sz(1) * 0.5);
        hi = lo + sz;
    }
    const scalar dx = hi(0) - lo(0), dy = hi(1) - lo(1);
    if (std::abs(dx) < 1e-12 || std::abs(dy) < 1e-12)
        return drawn_view_center;

    const scalar u = (s(0) - lo(0)) / dx;
    const scalar v = 1 - (s(1) - lo(1)) / dy;
    return drawn_view_center + vec2((u - 0.5) * 2, (v - 0.5) * 2).cwiseProduct(drawn_view_half);
}

std::function<vec2()> Shader::tracker(std::function<vec2()> world, vec2 offset) {
    // weak, so a tracked shader that goes away leaves the follower harmless
    std::weak_ptr<Shader> self = std::static_pointer_cast<Shader>(ScreenPrimitive::get(pid));
    return [self, world, offset]() -> vec2 {
        auto s = self.lock();
        if (!s || !world) return vec2(0.5, 0.5);
        return s->worldToScreen(world()) + offset;
    };
}

std::function<vec2()> Shader::tracker(const vec2& world, const vec2& offset) {
    return tracker(std::function<vec2()>([world] { return world; }), offset);
}

void Shader::display(const StateInSlide& sis, float global_alpha) {
    // a hidden pass only feeds other shaders, it renders but never blits
    if (hidden || !compiled || !buf[cur].tex[0])
        return;
    ImVec2 pmin, pmax;
    screenRect(sis, pmin, pmax);
    const ImVec2 size(pmax.x - pmin.x, pmax.y - pmin.y);

    const ImU32 col = ImColor(1.f, 1.f, 1.f, global_alpha);
    // V flipped, the FBO texture is bottom-left origin and ImGui is top-left
    ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)buf[cur].tex[0],
                                         pmin, pmax, ImVec2(0, 1), ImVec2(1, 0), col);
}

vec2 Shader::getSize() const {
    // the default covers the slide, also before the first frame has sized it
    if (!explicit_resolution)
        return vec2(Canvas::aspect, 1) * (1080 * Canvas::pixelScale());

    return vec2(res_x, res_y) * Canvas::pixelScale();
}

// Deferred so a shader can see this frame's scene depth. ImGui only records
// draw commands here and executes them at ImGuiRender(), after the scene pass. Only shaders using scene depth
// defer this way, and everything else renders inline.
void Shader::ImGuiRenderCallback(const ImDrawList*, const ImDrawCmd* cmd) {
    Shader* self = static_cast<Shader*>(cmd->UserCallbackData);
    // the draw list outlives the frame's C++ scope, so a Shader freed between
    // recording and execution would leave a dangling pointer here
    if (std::find(all_shaders.begin(), all_shaders.end(), self) == all_shaders.end())
        return;
    self->runNextPendingRender();
}

// Render one recorded placement. A queue, not a single slot, because every
// placement is recorded before any callback runs, one slot per placement
void Shader::runNextPendingRender() {
    if (pending_next >= pending.size())
        return; // more callbacks than records
    const PendingRender job = pending[pending_next++];

    pending_pmin = job.pmin;
    pending_pmax = job.pmax;
    use_pending_rect = true;

    // This runs inside the C render loop of ImGui, where an exception that escapes is undefined behavior
    // and gives no stack trace. renderToTexture can throw.
    try {
        renderToTexture(job.time, job.sis);
    } catch (const std::exception& e) {
        reportRenderError(e.what());
    } catch (...) {
        reportRenderError("unknown exception");
    }

    use_pending_rect = false;
}

void Shader::reportRenderError(const std::string& what) {
    // once per shader, this would otherwise fire every frame of the talk
    if (render_error_reported)
        return;
    render_error_reported = true;
    spdlog::error("[shader] '{}' threw while rendering from the ImGui draw callback : {}"
                  " (further occurrences on this shader are not reported)",
                  from_file ? source_file.string() : "<inline>", what);
}

void Shader::drawWith(const TimeObject& t, const StateInSlide& sis, float alpha) {
    // A shader built before the deck was initialized could not resolve its path yet.
    // The first draw is always after the initialization, so it tries again here.
    if (from_file && load_failed)
        reloadFromFile();

    const bool defer = wants_scene_depth && !hidden;

    if (defer) {
        // one record list per frame, a frame whose callbacks never ran is dropped
        const int now = ImGui::GetFrameCount();
        if (now != record_frame) {
            pending.clear();
            pending_next = 0;
            record_frame = now;
        }

        // anything needing ImGui's window state has to be read now, not from
        // the callback, where there is no current window
        ImVec2 pmin, pmax;
        screenRect(sis, pmin, pmax);
        pending.push_back(PendingRender{t, sis, pmin, pmax});

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddCallback(&Shader::ImGuiRenderCallback, this);
        // Our GL work overwrites the state set up by ImGui.
        // This makes the backend restore it before the AddImage below is drawn.
        dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    } else {
        renderToTexture(t, sis);
    }

    // recorded after the callback, so by the time it draws, the texture holds
    // this frame's render
    display(sis, alpha);
}

void Shader::draw(const TimeObject& t, const StateInSlide& sis) {
    drawWith(t, sis, float(sis.getAlpha()));
}

void Shader::playIntro(const TimeObject& t, const StateInSlide& sis) {
    drawWith(t, sis, float(sis.getAlpha()));
}

void Shader::playOutro(const TimeObject& t, const StateInSlide& sis) {
    drawWith(t, sis, float(sis.getAlpha()));
}

std::vector<path> Shader::WatchedFiles() {
    std::vector<path> out;
    auto push = [&](const path& p) {
        if (p.empty()) return;
        std::error_code ec;
        auto c = std::filesystem::weakly_canonical(p, ec);
        const path& v = ec ? p : c;
        if (std::find(out.begin(), out.end(), v) == out.end())
            out.push_back(v);
    };
    for (auto* s : all_shaders) {
        if (s->from_file) push(s->source_file);
        for (const auto& [file, stamp] : s->include_deps)
            push(path(file));
    }
    return out;
}

int Shader::CompileAll() {
    const auto start = Time::now();
    int n = 0, failed = 0;
    for (auto* s : all_shaders) {
        if (s->from_file && s->load_failed)
            s->reloadFromFile(); // the project path is known now
        if (!s->needs_recompile)
            continue;
        s->recompile();
        ++n;
        if (!s->compiled || s->load_failed) {
            ++failed;
            spdlog::error("[shader] failed: {}", s->from_file ? s->source_file.string() : std::string("<inline>"));
        }
    }
    if (n)
        spdlog::info("[shader] compiled {} shader(s) in {:.2f}s, {} failed", n, TimeFrom(start), failed);
    return failed;
}

void Shader::HotReloadIfModified() {
    static auto last_refresh = Time::now();
    if (TimeFrom(last_refresh) < 0.2)
        return;
    last_refresh = Time::now();

    // a deck hot reload can move any keyframe's slide index, and those are
    // baked into every program, so a change invalidates all of them, not just
    // the file-backed ones
    {
        static std::string last_defines;
        static bool have_defines = false;
        std::string defines = keyframeSignature();
        if (have_defines && defines != last_defines) {
            spdlog::info("[shader] keyframes changed, recompiling {} shader(s)",
                         all_shaders.size());
            for (auto* s : all_shaders)
                s->needs_recompile = true;
        }
        last_defines = std::move(defines);
        have_defines = true;
    }

    for (auto* s : all_shaders) {
        std::error_code ec;
        if (s->from_file && s->load_failed) {
            s->reloadFromFile(); // re-resolves the path, now that the deck is up
            continue;
        }
        if (s->from_file) {
            auto t = std::filesystem::last_write_time(s->source_file, ec);
            if (!ec && t != s->last_modified) {
                spdlog::info("[shader] reloading {}", s->source_file.string());
                s->reloadFromFile();
                continue; // the re-expansion will refresh its includes
            }
        }
        // a shared header changed, the file is untouched but the program is stale
        for (const auto& [file, stamp] : s->include_deps) {
            auto t = std::filesystem::last_write_time(file, ec);
            if (ec || t == stamp)
                continue;
            spdlog::info("[shader] {} changed, recompiling {}", file,
                         s->from_file ? s->source_file.string() : std::string("<inline>"));
            s->needs_recompile = true;
            break;
        }
    }
}

} // namespace slope
