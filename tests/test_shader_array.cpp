// array uniforms, uploaded and clamped to the length the shader declares.
// Needs an OpenGL context, and skips when it cannot get one.
#include "slope.h"
#include "content/screen_primitives/gpu/Shader.h"
#include "content/config/GraphicsCard.h"
#include "GLFW/glfw3.h"
#include "imgui.h"

#include <iostream>
#include <optional>
#include <vector>

using namespace slope;

// ctest's skip code, see SKIP_RETURN_CODE in tests/CMakeLists.txt
static constexpr int kSkip = 125;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

// the shader copies the array into a buffer we can read back on the CPU
static const char* kSource = R"(
layout(std430, binding = 0) buffer Out { float result[]; };
uniform float w[8];
uniform int w_count;
void main() {
    for (int i = 0; i < 8; i++)
        result[i] = w[i];
    result[8] = float(w_count);
    fragColor = vec4(0.0);
}
)";

// "gl33" opens the window as slope does, with a 3.3 context on the NVIDIA card if there is one
int main(int argc, char** argv)
{
    const bool gl33 = argc > 1 && std::string(argv[1]) == "gl33";
    std::optional<PreferNvidia> nvidia;
    if (gl33)
        nvidia.emplace();
    if (!glfwInit()) {
        std::cout << "no GLFW, skipping" << std::endl;
        return kSkip;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, gl33 ? 3 : 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* win = glfwCreateWindow(8, 8, "slope_shader_array_test", nullptr, nullptr);
    if (!win) {
        std::cout << "no OpenGL context, skipping" << std::endl;
        glfwTerminate();
        return kSkip;
    }
    glfwMakeContextCurrent(win);
    if (gl33 && !glfwExtensionSupported("GL_ARB_shader_storage_buffer_object")) {
        std::cout << "no storage buffers in this context, skipping" << std::endl;
        glfwTerminate();
        return kSkip;
    }
    polyscope::view::createInitialViewport(); // done by polyscope::init, which this test does not call

    // the shader reads its on screen rectangle while rendering, so it wants a
    // current ImGui window even when nothing is displayed
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(8, 8);
    io.DeltaTime = 1.f / 60.f;
    unsigned char* pixels = nullptr;
    int fw = 0, fh = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &fw, &fh);
    io.Fonts->TexID = (ImTextureID)1;

    auto fx = Shader::Add(kSource);
    fx->setResolution(1, 1);
    fx->setHidden();
    fx->allocBuffer(0, 9 * sizeof(float));

    TimeObject t;
    StateInSlide sis;
    std::vector<float> back(9, -1.f);

    // one draw of the hidden shader, inside a frame it can read a window from
    auto render = [&] {
        ImGui::NewFrame();
        ImGui::Begin("test");
        fx->draw(t, sis);
        ImGui::End();
        ImGui::EndFrame();
    };

    const std::vector<float> five = {1, 2, 3, 4, 5};
    fx->set("w", five);
    render();
    CHECK(fx->readBuffer(0, back));
    for (int i = 0; i < 5; i++)
        CHECK(back[i] == five[i]);
    // the elements past the upload keep whatever they held, only the count moves
    CHECK(back[8] == 5.f);

    // longer than the shader declared, clamped rather than dropped or crashing
    std::vector<float> twelve(12);
    for (int i = 0; i < 12; i++)
        twelve[i] = float(10 + i);
    fx->set("w", twelve);
    render();
    CHECK(fx->readBuffer(0, back));
    for (int i = 0; i < 8; i++)
        CHECK(back[i] == twelve[i]);
    CHECK(back[8] == 8.f);

    // live values, re-read at every draw
    std::vector<float> live = {7, 7, 7};
    fx->bindArray("w", [&] { return live; });
    render();
    CHECK(fx->readBuffer(0, back));
    CHECK(back[0] == 7.f && back[2] == 7.f);
    CHECK(back[8] == 3.f);

    live = {9, 9};
    render();
    CHECK(fx->readBuffer(0, back));
    CHECK(back[0] == 9.f);
    CHECK(back[8] == 2.f);

    // keyframe queries answer the same in GLSL as in C++, skipped ones included
    {
        const std::map<std::string, int> kf{
            {"two", 2}, {"four", 4}, {"s", TimeObject::skippedBefore(2)},
            {"s4", TimeObject::skippedBefore(4)}, {"end", TimeObject::skippedBefore(6)}};
        std::map<int, TimeTypeSec> times;
        TimeObject::keyframes = &kf;
        TimeObject::slide_times = &times;
        const std::vector<std::string> names = {"two", "s", "s4", "end", "nope"};
        std::string body;
        int n = 0;
        auto out = [&](const std::string& e) {
            body += "result[" + std::to_string(n++) + "] = float(" + e + ");\n";
        };
        for (const auto& k : names) {
            for (const char* q : {"afterKeyframe", "beforeKeyframe", "atKeyframe", "slidesSinceKeyframe",
                                  "secondsSinceKeyframe", "duringKeyframe", "sinceKeyframe"})
                out(std::string(q) + "(\"" + k + "\")");
            for (const char* o : {"two", "four", "s"})
                out("duringKeyframe(\"" + k + "\", \"" + o + "\", true)");
        }
        auto kfx = Shader::Add("layout(std430, binding = 0) buffer Out { float result[]; };\n"
                               "void main() {\n" + body + "fragColor = vec4(0.0);\n}\n");
        kfx->setResolution(1, 1);
        kfx->setHidden();
        kfx->allocBuffer(0, n * sizeof(float));
        std::vector<float> got(n, -1.f);
        for (int slide = 0; slide < 6; slide++)
            for (float p : {0.2f, 0.7f, 1.f}) {
                times.clear();
                for (int i = 0; i <= slide; i++)
                    times[i] = i;
                t.absolute_frame_number = slide;
                t.slide_progress = p;
                t.from_begin = slide + 0.5;
                ImGui::NewFrame();
                ImGui::Begin("test");
                kfx->draw(t, sis);
                ImGui::End();
                ImGui::EndFrame();
                CHECK(kfx->readBuffer(0, got));
                std::vector<double> want;
                for (const auto& k : names) {
                    for (double v : {double(t.afterKeyframe(k)), double(t.beforeKeyframe(k)), double(t.atKeyframe(k)),
                                     double(t.slidesSinceKeyframe(k)), double(t.secondsSinceKeyframe(k)),
                                     double(t.duringKeyframe(k)), double(t.sinceKeyframe(k))})
                        want.push_back(v);
                    for (const char* o : {"two", "four", "s"})
                        want.push_back(t.duringKeyframe(k, o, true));
                }
                for (int i = 0; i < n; i++)
                    if (std::abs(got[i] - want[i]) > 1e-4) {
                        std::cerr << "query " << i << " on slide " << slide << " at " << p << " : GLSL "
                                  << got[i] << ", C++ " << want[i] << std::endl;
                        failures++;
                    }
            }
        TimeObject::keyframes = nullptr;
        TimeObject::slide_times = nullptr;
    }

    fx.reset();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();

    if (failures == 0)
        std::cout << "all shader array checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}
