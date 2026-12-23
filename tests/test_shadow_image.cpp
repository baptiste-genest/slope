// Checks a few pixels in the light and in the shadow on exported slides.
// The camera and the sun are placed so that the shade of a ball falls on its left.
#include "slope.h"
#include "content/polyscope_primitives/ShadowFit.h"
#include "extern/stb_image.h"
#include "GLFW/glfw3.h"
#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>

using namespace slope;
namespace fs = std::filesystem;

// skip code of ctest, see SKIP_RETURN_CODE in tests/CMakeLists.txt
static constexpr int kSkip = 125;
static constexpr int W = 640, H = 360;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static const glm::vec3 kEye(0, -4, 4);

static void testFit() {
    using namespace shadow_fit;
    const glm::mat4 camera = glm::perspective(glm::radians(45.f), 16.f / 9, 0.01f, 200.f) *
                             glm::lookAt(kEye, glm::vec3(0), glm::vec3(0, 0, 1));
    const glm::vec3 up(0, 0, 1), light = glm::normalize(glm::vec3(1, 0, 1));
    const Caster ball{glm::vec3(-0.3f), glm::vec3(0.3f)};
    const Caster lost{{40, 40, 0}, {40.1f, 40.1f, 0.1f}};
    const Caster ground{{-50, -50, -0.3f}, {50, 50, -0.3f}, 1, true};

    // the whole scene when it is all in view, and only what is in view otherwise
    const auto alone = regions({ball}, light, camera, up, -0.3f, 0.1f);
    CHECK(alone.size() == 1);
    CHECK(std::abs(alone[0].radius - 1.1f * ball.radius()) < 1e-5f);
    const auto far = regions({ball, lost}, light, camera, up, -0.3f, 0.1f);
    CHECK(far[0].radius < 2);
    CHECK(glm::length(far[0].center - glm::dot(far[0].center, light) * light) < 1);
    CHECK(regions({ball, ground}, light, camera, up, std::nullopt, 0.1f)[0].radius < 15);
    // seen up to the horizon, a close region and a wide one
    const glm::mat4 low = glm::perspective(glm::radians(45.f), 16.f / 9, 0.01f, 200.f) *
                          glm::lookAt(glm::vec3(0, -4, 0.5f), glm::vec3(0), up);
    const auto deep = regions({ball, ground}, light, low, up, std::nullopt, 0.1f);
    CHECK(deep.size() == 2);
    CHECK(deep.size() == 2 && 2 * deep[0].radius <= deep[1].radius);

    // the up axis is found from the view, even from high above
    auto axis = [](const glm::vec3& eye, const glm::vec3& up) { return CameraView::upAxisOf(glm::lookAt(eye, glm::vec3(0), up)); };
    CHECK(axis({0.3f, -1, 6}, {0, 0, 1}) == vec(0, 0, 1));
    CHECK(axis({2, 5, 3}, {0, -1, 0}) == vec(0, -1, 0));

    // the ground and the isolated point are ignored in the size of the objects
    CHECK(std::abs(size({ball, lost, ground}) - ball.radius()) < 1e-5f);
    CHECK(std::abs(floorUnder({ball}, up).height + 0.3f) < 0.01f);
    CHECK(floorUnder({ball}, up).share == 1);
    CHECK(floorUnder({ball, ground}, up).share == 0);
    CHECK(std::abs(floorUnder({ball}, -up).height + 0.3f) < 0.01f);
}

// Gray level, from 0 to 255, around a point of the scene.
struct Render {
    unsigned char* pixels = nullptr;
    int w = 0, h = 0;

    explicit Render(int slide) {
        const auto png = fs::temp_directory_path() / ("slope_export_slide_" + std::to_string(slide) + ".png");
        int channels;
        pixels = stbi_load(png.string().c_str(), &w, &h, &channels, 3);
        CHECK(pixels && w == W && h == H);
    }
    ~Render() { stbi_image_free(pixels); }
    double at(const glm::vec3& p, const glm::vec3& eye = kEye) const {
        if (!pixels)
            return -1;
        const glm::mat4 VP = glm::perspective(glm::radians(45.f), float(W) / H, 0.01f, 100.f) *
                             glm::lookAt(eye, glm::vec3(0), glm::vec3(0, 0, 1));
        const glm::vec4 q = VP * glm::vec4(p, 1);
        const int x = int((0.5f + 0.5f * q.x / q.w) * w), y = int((0.5f - 0.5f * q.y / q.w) * h);
        double sum = 0;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                for (int c = 0; c < 3; c++)
                    sum += pixels[3 * ((y + dy) * w + x + dx) + c];
        return sum / 27;
    }
};

Slideshow show;

int main() {
    testFit();

#if defined(__APPLE__) || defined(_WIN32)
    // only Linux can draw without a display, see test_export.cpp
    if (!glfwInit())
        return failures ? 1 : kSkip;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    if (!glfwCreateWindow(4, 4, "slope_shadow_probe", nullptr, nullptr))
        return failures ? 1 : kSkip;
#endif

    // exports go to the temporary folder, which test_export uses too
    const fs::path project = fs::temp_directory_path() / "slope_test_shadow_image";
    fs::remove_all(project);
    fs::create_directories(project);
#ifndef _WIN32
    setenv("TMPDIR", project.c_str(), 1);
#endif

    std::vector<std::string> args = {(project / "test_shadow_image").string(), "--project_path", project.string(), "--export",
                                     "--no_slide_numbers", "--resolution", std::to_string(W) + "x" + std::to_string(H)};
    std::vector<char*> argv;
    for (auto& a : args)
        argv.push_back(a.data());
    show.init("shadow_image", int(argv.size()), argv.data());

    auto ball = Point::Add(vec(0, 0, 0), 0.3);
    auto lost = Point::Add(vec(40, 40, 0), 0.05);
    auto wide = Mesh::Add({vec(-50, -50, -0.3), vec(50, -50, -0.3), vec(50, 50, -0.3), vec(-50, 50, -0.3)}, {{0, 1, 2, 3}});
    auto camera = CameraView::Add(vec(0, -4, 4), vec(0, 0, 0), vec(0, 0, 1));
    auto near = CameraView::Add(vec(0, -2.2, 2.2), vec(0, 0, 0), vec(0, 0, 1));
    auto nearer = CameraView::Add(vec(0, -1.6, 1.6), vec(0, 0, 0), vec(0, 0, 1));
    const Sun sun{.from = vec(1, 0, 1), .floor = Sun::Floor{.automatic = true}};

    show << camera << ball;                                                     // 0, no sun
    show << newFrame << camera << sun << ball;                                  // 1, automatic floor
    show << newFrame << camera << Sun{.from = vec(1, 0, 1), .only_here = true} << ball; // 2, no floor
    show << newFrame << camera << ball << lost;                                 // 3
    show << newFrame << camera << ball << wide;                                 // 4
    show << newFrame << camera << Sun{.from = vec(NAN, 0, 1), .only_here = true} << ball; // 5
    show << newFrame << camera << Sun{.off = true, .only_here = true} << ball << wide; // 6
    show << newFrame << near << ball << wide;                                   // 7
    show << newFrame << nearer << ball << wide;                                 // 8
    show << newFrame << camera << NoShadow(ball->at()) << wide;                 // 9
    show.run();

    // on the floor, 0.6 away on both sides, and past the end of the shade
    const glm::vec3 shade(-0.55f, 0, -0.3f), light(0.55f, 0, -0.3f), past(-1.f, 0, -0.3f);
    // in the corner of the square around the shade, which is round
    const glm::vec3 corner(-0.66f, 0.29f, -0.3f);
    const glm::vec3 lit_side(0.2f, -0.1f, 0.2f), dark_side(-0.25f, -0.1f, 0.05f);
    const Render none(0), plain(1), no_floor(2), far(3), ground(4), nan(5), ground_off(6), close(7), closer(8), without(9);

    CHECK(plain.at(shade) < 0.8 * none.at(shade));
    CHECK(std::abs(plain.at(light) - none.at(light)) < 3);
    CHECK(std::abs(plain.at(past) - none.at(past)) < 3);
    // the ball itself is shaded on the side away from the sun
    CHECK(plain.at(dark_side) / none.at(dark_side) < plain.at(lit_side) / none.at(lit_side) - 0.1);
    CHECK(std::abs(no_floor.at(shade) - none.at(shade)) < 3);

    // an isolated point or a huge ground does not change the shadow
    CHECK(std::abs(far.at(shade) - plain.at(shade)) < 6);
    CHECK(std::abs(far.at(past) - plain.at(past)) < 3);
    CHECK(std::abs(plain.at(corner) - none.at(corner)) < 6);
    CHECK(std::abs(far.at(corner) - none.at(corner)) < 6);
    CHECK(ground.at(corner) > 0.9 * ground_off.at(corner));
    CHECK(ground.at(shade) < 0.8 * ground_off.at(shade));
    CHECK(ground.at(past) > 0.9 * ground_off.at(past));
    CHECK(ground.at(light) > 0.9 * ground_off.at(light));

    // an object without shadow still receives the light
    CHECK(std::abs(without.at(shade) - without.at(light)) < 6);
    CHECK(without.at(dark_side) < without.at(lit_side) - 10);

    // the edge of the shade stays in place when the camera comes closer
    for (float x = -0.64f; x > -0.82f; x -= 0.02f) {
        const glm::vec3 edge(x, 0, -0.3f);
        CHECK(std::abs(close.at(edge, {0, -2.2f, 2.2f}) - closer.at(edge, {0, -1.6f, 1.6f})) < 8);
        CHECK(std::abs(close.at(edge, {0, -2.2f, 2.2f}) - ground.at(edge)) < 12);
    }

    // a sun without direction does not change the scene
    CHECK(std::abs(nan.at(lit_side) - none.at(lit_side)) < 3);

    if (failures == 0) {
        fs::remove_all(project);
        std::cout << "shadow image : all checks passed" << std::endl;
    }
    return failures ? 1 : 0;
}
