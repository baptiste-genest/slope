// Checks the viewports of a deck, then a few pixels of exported slides that have several viewports.
#include "slope.h"
#include "extern/stb_image.h"
#include "slides/core/SlideViewports.h"
#include "slides/deck/DeckLoader.h"
#include "GLFW/glfw3.h"
#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace slope;
namespace fs = std::filesystem;

// skip code of ctest, see SKIP_RETURN_CODE in tests/CMakeLists.txt
static constexpr int kSkip = 125;
static constexpr int W = 640, H = 480;
// the slide is 16:9, so there are bars above and below
static constexpr int slideH = 360, slideY = 60;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static fs::path project;

static std::vector<Slide> build(const std::string& body) {
    static DeckLoader deck;
    std::ofstream(project / "deck.yaml") << body;
    deck.init(project / "deck.yaml");
    SlideManager show;
    deck.build(show);
    std::vector<Slide> slides;
    for (int i = 0; i < show.getNumberSlides(); i++)
        slides.push_back(show.getSlide(i));
    SlideViewports::complete(slides);
    return slides;
}

// True when the deck gives an error that contains every word.
static bool refused(const std::string& items, const std::vector<std::string>& words) {
    try {
        build("slides:\n  - frame:\n" + items);
    } catch (const std::exception& e) {
        const std::string error = e.what();
        for (const auto& w : words)
            if (error.find(w) == std::string::npos) {
                std::cerr << "no \"" << w << "\" in : " << error << std::endl;
                return false;
            }
        return true;
    }
    return false;
}

static int objectsIn(const Slide& s, const ViewportPtr& v) {
    int n = 0;
    for (const auto& [p, sis] : s)
        n += std::count(sis.viewports.begin(), sis.viewports.end(), v);
    return n;
}

static void testDeck() {
    std::ofstream(project / "tri.obj") << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    const auto left = Viewport::Add("left"), right = Viewport::Add("right"), main = Viewport::Main();
    CHECK(Viewport::Add("left") == left);

    auto s = build(R"(
slides:
  - frame:
      - mesh: tri.obj
        id: a
      - step
      - viewport: main
        at: moved
      - mesh: tri.obj
        id: b
        in: right
      - step
      - set: b
        in: [main, left]
      - step
      - remove: b
      - viewport: main
  - frame:
      - mesh: tri.obj
        id: c
        in: left
      - mesh: tri.obj
        id: d
        in: [left, right]
      - step
      - remove: left
)");
    CHECK(s.size() == 6);
    // the full scene has a place on every slide, so that it can glide
    for (const auto& slide : s)
        CHECK(slide.contains(main));
    CHECK(s[0].at(main).getExtent() == vec2(1, 1));
    CHECK(std::dynamic_pointer_cast<LabelAnchor>(s[1].at(main).anchor));
    CHECK(!std::dynamic_pointer_cast<LabelAnchor>(s[3].at(main).anchor));
    // a viewport comes and leaves with its objects
    CHECK(!s[0].contains(right) && s[1].contains(right) && !s[2].contains(right));
    CHECK(s[2].contains(left) && !s[3].contains(left));
    CHECK(objectsIn(s[4], left) == 2 && objectsIn(s[4], right) == 1);
    // without left, the object that is only there leaves and the other one stays on the right
    CHECK(!s[5].contains(left) && objectsIn(s[5], right) == 1);
    CHECK(s[5].size() == s[4].size() - 2);
    // every viewport has a camera, and keeps it while it stays
    CHECK(s[1].cameras.at(right) && s[4].cameras.at(left));
    CHECK(s[5].cameras.at(right) == s[4].cameras.at(right));

    // one camera for two viewports, and the full scene keeps its own
    std::ofstream(project / "front.json") << R"({"fov": 45.0, "viewMat": [1,0,0,0, 0,1,0,0, 0,0,1,-3, 0,0,0,1]})";
    s = build(R"(
slides:
  - frame:
      - mesh: tri.obj
        in: [left, right]
      - camera: front
        in: [left, right]
)");
    CHECK(s[0].cameras.at(left) == s[0].cameras.at(right));
    CHECK(!s[0].camera);

    CHECK(refused("      - latex: x\n        in: left\n", {"in:", "latex", "below: left"}));
    CHECK(refused("      - mesh: tri.obj\n        in: tri\n      - remove: tri\n", {"tri", "viewport", "id:"}));
    CHECK(refused("      - viewport: left\n        rot: 10\n", {"left", "rot:"}));
    CHECK(refused("      - viewport: left\n        alpha: 0.5\n", {"left", "alpha:"}));
    CHECK(refused("      - viewport: left\n        resolution: [10, 10]\n", {"left", "at: [x, y]"}));
    CHECK(refused("      - viewport: left\n        at: [0.5, 0.5]\n        resolution: [0.45, 0.7]\n", {"left", "pixels", "[900, 700]"}));
    CHECK(refused("      - viewport: main\n        background: red\n", {"main", "- background:"}));
    CHECK(refused("      - viewport: main\n      - remove: main\n", {"main", "cannot be removed"}));
    CHECK(refused("      - mesh: tri.obj\n        in: []\n", {"in:", "empty"}));

    // a camera without a saved view follows a vertex
    s = build(R"(
slides:
  - frame:
      - mesh: tri.obj
        in: left
      - camera: left
        in: left
        follow: {object: tri, vertex: 1}
      - step
      - camera: front
        in: left
)");
    CHECK(s[0].cameras.at(left)->isFollowing() && s[0].cameras.at(left)->isFraming());
    CHECK(!s[1].cameras.at(left)->isFollowing());

    // without a saved view, the objects are framed again in each frame, and the steps of a frame keep the camera
    const std::string frames = R"(
slides:
  - frame:
      - mesh: tri.obj
        in: [left, right]
      - camera: left
        in: left
        follow: {object: tri, vertex: 1}
      - step
      - latex: x
        at: [0.5, 0.5]
  - frame:
      - mesh: tri.obj
        in: [left, right]
      - camera: left
        in: left
        follow: {object: tri, vertex: 1}
      - step
      - latex: x
        at: [0.5, 0.5]
)";
    s = build(frames);
    for (const auto& v : {left, right}) {
        CHECK(s[0].cameras.at(v) == s[1].cameras.at(v) && s[2].cameras.at(v) == s[3].cameras.at(v));
        CHECK(s[0].cameras.at(v) != s[2].cameras.at(v));
    }
    CHECK(s[2].cameras.at(left)->isFollowing());
    // "fly:" works without a saved view
    s = build("slides:\n  - frame:\n      - mesh: tri.obj\n        in: left\n      - camera: left\n        in: left\n        fly: 2\n");
    s[0].cameras.at(left)->enable(true);
    CHECK(CameraView::current->replayed && CameraView::current->replayed->seconds == 2);
    CameraView::endReplay();
    // a saved view stays from one frame to the next
    fs::copy_file(project / "front.json", project / "right.json");
    s = build(frames);
    CHECK(s[0].cameras.at(right) == s[3].cameras.at(right));
    fs::remove(project / "right.json");

    const std::string tri = "      - mesh: tri.obj\n        in: left\n";
    CHECK(!refused(tri + "      - latex: x\n        follow: {object: tri, vertex: 0, in: left}\n", {}));
    CHECK(!refused(tri + "      - arrow:\n          from: [0.1, 0.1]\n          to: {follow: [0, 1, 0], in: left}\n", {}));
    CHECK(refused(tri + "      - latex: x\n        follow: {object: tri, vertex: 0, in: other}\n", {"other", "in: other"}));
    CHECK(refused(tri + "      - latex: x\n        follow: left.tip\n", {"left.tip", "\"tip\""}));
    CHECK(refused(tri + "      - arrow:\n          from: [0.1, 0.1]\n          to: {follow: tip, in: left}\n", {"arrow", "ear.tip"}));
    CHECK(refused("      - viewport: left\n        follow: tip\n", {"left", "- camera: left", "in: left"}));
    CHECK(refused("      - mesh: tri.obj\n        in: left\n      - camera: left\n        in: left\n        follow: tri\n", {"tri", "{object: tri, vertex: 0}"}));
    CHECK(refused("      - camera: front\n        follow: nothing\n", {"nothing", "no snippet variable"}));
}

// A camera turned by hand stays when the deck is built again, in the full scene and in a viewport.
static void testReload() {
    const auto left = Viewport::Add("left");
    auto side = [] { return CameraView::Add(vec(3, 0, 0), vec(0, 0, 0), vec(0, 0, 1)); };
    auto turn = [] { polyscope::view::viewMat = glm::rotate(polyscope::view::viewMat, 0.3f, glm::vec3(0, 0, 1)); };
    auto slide = [&](const CameraViewPtr& c) {
        Slide s;
        s.camera = c;
        s.cameras[left] = c;
        return s;
    };
    auto view = [](const ViewportPtr& v) {
        Viewport::Scope in(*v);
        return polyscope::view::viewMat;
    };
    slide(side()).setCam(false);
    std::map<ViewportPtr, glm::mat4> placed, turned;
    for (const auto& v : {Viewport::Main(), left}) {
        placed[v] = view(v);
        Viewport::Scope in(*v);
        turn();
        turned[v] = polyscope::view::viewMat;
    }
    slide(side()).setCam(true, true);
    for (const auto& [v, m] : turned)
        CHECK(view(v) == m);
    // another view, or a jump to the slide, moves it
    slide(CameraView::Add(vec(0, 3, 0), vec(0, 0, 0), vec(0, 0, 1))).setCam(true, true);
    for (const auto& [v, m] : turned)
        CHECK(view(v) != m);
    slide(side()).setCam(false);
    for (const auto& [v, m] : placed)
        CHECK(view(v) == m);
}

static void testLabels() {
    auto numbers = [](const std::string& label) {
        std::ifstream f(project / (label + ".pos"));
        int n = 0;
        for (double x; f >> x;)
            n++;
        return n;
    };
    // the size is only written when there is one
    auto text = LabelAnchor::Add("text_label"), view = LabelAnchor::Add("view_label");
    CHECK(numbers("text_label") == 5);
    text->writePosAtLabel(0.2, 0.3, true);
    AnchorState s = view->readFromLabel();
    s.w = 0.4, s.h = 0.6;
    view->writeToSession(s);
    LabelAnchor::saveAllDirty();
    CHECK(numbers("text_label") == 5 && numbers("view_label") == 7);
    std::ofstream(project / "old_label.pos") << "0.1 0.2 2";
    std::ofstream(project / "sized_label.pos") << "0.1 0.2 1 0 1 0.3 0.5";
    CHECK(LabelAnchor::Add("old_label")->getExtent() == vec2(0, 0) && LabelAnchor::Add("old_label")->getScale() == 2);
    CHECK(LabelAnchor::Add("sized_label")->getExtent() == vec2(0.3, 0.5));
}

struct Render {
    unsigned char* pixels;
    int w = 0, h = 0;
    explicit Render(int slide) {
        const auto png = fs::temp_directory_path() / ("slope_export_slide_" + std::to_string(slide) + ".png");
        int channels;
        pixels = stbi_load(png.string().c_str(), &w, &h, &channels, 3);
        CHECK(pixels && w == W && h == H);
    }
    ~Render() { stbi_image_free(pixels); }
    // Average color around a relative position of the slide.
    glm::vec3 at(double x, double y) const {
        glm::vec3 sum(0);
        if (!pixels)
            return sum;
        const int px = int(x * W), py = slideY + int(y * slideH);
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                for (int c = 0; c < 3; c++)
                    sum[c] += pixels[3 * ((py + dy) * w + px + dx) + c] / 9.f;
        return sum;
    }
};

static bool near(const glm::vec3& a, const glm::vec3& b, float most) {
    return glm::length(a - b) < most;
}
static bool isRed(const glm::vec3& c) { return c.r > 1.5f * c.g && c.r > 1.5f * c.b; }
static bool isBlue(const glm::vec3& c) { return c.b > 1.5f * c.r && c.b > 1.5f * c.g; }
static bool isWhite(const glm::vec3& c) { return near(c, glm::vec3(255), 6); }

Slideshow show;

int main() {
#if defined(__APPLE__) || defined(_WIN32)
    // only Linux can draw without a display, see test_export.cpp
    if (!glfwInit())
        return kSkip;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    if (!glfwCreateWindow(4, 4, "slope_viewport_probe", nullptr, nullptr))
        return kSkip;
#endif
    // exports go to the temporary folder, which test_export uses too
    project = fs::temp_directory_path() / "slope_test_viewports";
    fs::remove_all(project);
    fs::create_directories(project);
#ifndef _WIN32
    setenv("TMPDIR", project.c_str(), 1);
#endif
    std::vector<std::string> args = {(project / "test_viewports").string(), "--project_path", project.string(), "--export",
                                     "--no_slide_numbers", "--resolution", std::to_string(W) + "x" + std::to_string(H)};
    std::vector<char*> argv;
    for (auto& a : args)
        argv.push_back(a.data());
    show.init("viewports", int(argv.size()), argv.data());
    Options::ProjectViewsPath = Options::ProjectDataPath = project.string() + "/";

    testDeck();
    testReload();
    testLabels();

    const auto left = Viewport::Add("left"), right = Viewport::Add("right"), inset = Viewport::Add("inset"), scene = Viewport::Main();
    const vec2 L(0.25, 0.5), R(0.75, 0.5), half(0.5, 0.8);
    auto red = Point::Add(vec(0, 0, 0), 0.4), blue = Point::Add(vec(5, 0, 0), 0.4), ball = Point::Add(vec(0, 0, 0), 0.3);
    red->setColor(Color(0.9f, 0.05f, 0.05f));
    blue->setColor(Color(0.05f, 0.05f, 0.9f));
    auto camera = CameraView::Add(vec(0, -4, 4), vec(0, 0, 0), vec(0, 0, 1));
    const Sun sun{.from = vec(1, 0, 1), .floor = Sun::Floor{.height = -0.3}};

    // 0, each object is framed in its own viewport
    show << left->at(L, half) << right->at(R, half) << In(left, red) << In(right, blue);
    // 1, both in one viewport, and the other one leaves
    show << inNextFrame << In(left, blue);
    // 2, the full scene
    show << newFrame << camera << red;
    // 3, the scene in a corner, and the blue ball on the other side
    show << inNextFrame << scene->at(vec2(0.25, 0.25), vec2(0.5, 0.5)) << right->at(R, half) << In(right, blue);
    // 4, an inset with a background on top of the scene
    show << newFrame << camera << In({scene, inset}, red)
         << Viewport::with(inset->at(vec2(0.8, 0.3), vec2(0.3, 0.4)), {.background = Color(0.2f, 0.8f, 0.2f)});
    // 5 and 6, a shadow follows the scene when it moves
    show << newFrame << camera << sun << ball;
    show << inNextFrame << scene->at(vec2(0.25, 0.25), vec2(0.5, 0.5)) << right->at(R, half) << In(right, blue);
    // 7 and 8, the camera follows the blue ball, in the full scene and in a viewport
    auto on_blue = CameraView::Add(vec(0, -4, 4), vec(0, 0, 0), vec(0, 0, 1));
    on_blue->setFollow("blue", [] { return std::optional<vec>(vec(5, 0, 0)); });
    show << newFrame << on_blue << blue;
    show << newFrame << camera << red << right->at(R, half) << In(right, blue) << In(right, on_blue);
    // 9 to 12, the shadows in the left viewport are the same with and without an object in the right one
    // the ball behind is seen through the transparent one, which needs a second pass
    auto behind = Point::Add(vec(-0.3, 0.6, -0.4), 0.35), small = Point::Add(vec(0.3, 0, 0.6), 0.2);
    auto close = CameraView::Add(vec(0, -2, 1.6), vec(0, 0, 0), vec(0, 0, 1));
    const Sun front{.from = vec(0.5, -1, 1), .floor = Sun::Floor{.height = -0.3}};
    for (const scalar alpha : {1., 0.6}) {
        for (const bool other : {false, true}) {
            show << newFrame << front << left->at(L, half) << In(left, ball->at(alpha)) << In(left, behind) << In(left, close);
            if (other)
                show << right->at(R, half) << In(right, small) << In(right, close);
        }
    }
    // 13 and 14, a green mark on the blue ball, seen by a viewport whose camera frames the objects, then by the moved scene
    auto mark = Shader::Add("void main() { fragColor = vec4(0., 1., 0., 1.); }", 30, 30);
    show << newFrame << mark->at([&] { return inset->toSlide(vec(5, 0, 0)).value_or(vec2(0, 0)); }) << inset->at(L, half) << In(inset, red) << In(inset, blue);
    show << newFrame << mark->at([&] { return scene->toSlide(vec(0, 0, 0)).value_or(vec2(0, 0)); }) << scene->at(R, half) << camera << blue << red;
    // 15 and 16, a new frame frames its own objects
    show << newFrame << left->at(L, half) << In(left, red);
    show << newFrame << left->at(L, half) << In(left, blue);
    // 17, points behind the camera of the scene and of a viewport are not on the slide
    auto other_mark = Shader::Add("void main() { fragColor = vec4(0., 1., 0., 1.); }", 30, 30);
    show << newFrame << camera << red << inset->at(L, half) << In(inset, red)
         << mark->at([] { return WorldToScreen(vec(0.1, -8, 8)); })
         << other_mark->at([&] { return inset->toSlide(vec(20, 0.5, 1)).value_or(vec2(0.5, 0.5)); });
    // 18, an object hidden by hand in the full scene stays hidden
    show << newFrame << camera << blue << red << inset->at(L, half) << In(inset, ball) << mark->at([&] {
        red->pc->setViewportVisibility(0, false);
        return vec2(0.9, 0.9);
    });
    show.run();

    const Render apart(0), together(1), full(2), corner(3), detail(4), lit(5), lit_corner(6), followed(7), followed_aside(8);
    CHECK(isRed(apart.at(0.25, 0.5)) && isBlue(apart.at(0.75, 0.5)));
    CHECK(isWhite(apart.at(0.03, 0.5)) && isWhite(apart.at(0.5, 0.5)));
    CHECK(isWhite(together.at(0.75, 0.5)));
    CHECK(isRed(full.at(0.5, 0.5)));
    CHECK(isRed(corner.at(0.25, 0.25)) && isWhite(corner.at(0.5, 0.5)) && isBlue(corner.at(0.75, 0.5)));
    CHECK(isRed(detail.at(0.5, 0.5)) && isRed(detail.at(0.8, 0.3)));
    CHECK(near(detail.at(0.66, 0.12), glm::vec3(51, 204, 51), 12));

    // the rectangle has the shape of the slide, so the image is the same at half size
    int dark = 0;
    for (double x = 0.3; x < 0.7; x += 0.02)
        for (double y = 0.35; y < 0.7; y += 0.04) {
            const auto a = lit.at(x, y), b = lit_corner.at(0.5 * x, 0.5 * y);
            // the edges are not as sharp in the small one
            const float edge = glm::length(lit.at(x + 0.008, y) - lit.at(x - 0.008, y)) + glm::length(lit.at(x, y + 0.012) - lit.at(x, y - 0.012));
            CHECK(near(a, b, 14 + edge));
            dark += a.r < 200 && std::abs(a.r - a.b) < 4;
        }
    CHECK(dark > 3);
    CHECK(isBlue(lit_corner.at(0.75, 0.5)));
    for (const int slide : {9, 11}) {
        const Render alone(slide), both(slide + 1);
        int shadow = 0;
        for (double x = 0.03; x < 0.48; x += 0.01)
            for (double y = 0.12; y < 0.88; y += 0.02) {
                CHECK(near(alone.at(x, y), both.at(x, y), 3));
                const auto c = both.at(0.5 + x, y);
                shadow += c.r < 235 && std::abs(c.r - c.b) < 3;
            }
        CHECK(shadow > 5);
    }
    for (const int slide : {13, 14}) {
        const Render marked(slide);
        vec2 sum(0, 0);
        int count = 0;
        for (double x = 0.01; x < 0.99; x += 0.004)
            for (double y = 0.01; y < 0.99; y += 0.007) {
                const auto c = marked.at(x, y);
                if (c.g > 1.5f * c.r && c.g > 1.5f * c.b)
                    sum += vec2(x, y), count++;
            }
        CHECK(count > 0);
        if (!count)
            continue;
        // the mark is at the center of the ball, so the ball is visible at the same distance on each side
        const vec2 at = sum / count;
        double reach[4] = {0, 0, 0, 0};
        const vec2 side[4] = {vec2(1, 0), vec2(-1, 0), vec2(0, 1), vec2(0, -1)};
        for (int k = 0; k < 4; k++)
            for (double d = 0.02; d < 0.2; d += 0.002) {
                const vec2 q = at + d * vec2(side[k](0), side[k](1) * 16 / 9);
                const auto c = marked.at(q(0), q(1));
                if (slide == 13 ? isBlue(c) : isRed(c))
                    reach[k] = d;
            }
        CHECK(reach[0] > 0.02 && reach[2] > 0.02);
        CHECK(std::abs(reach[0] - reach[1]) < 0.012 && std::abs(reach[2] - reach[3]) < 0.012);
    }
    CHECK(isRed(Render(15).at(0.25, 0.5)) && isBlue(Render(16).at(0.25, 0.5)));
    const Render behind_camera(17);
    int green = 0;
    for (double x = 0.01; x < 0.99; x += 0.01)
        for (double y = 0.01; y < 0.99; y += 0.02) {
            const auto c = behind_camera.at(x, y);
            green += c.g > 1.5f * c.r && c.g > 1.5f * c.b;
        }
    CHECK(green == 0);
    CHECK(isWhite(Render(18).at(0.5, 0.5)));
    CHECK(isBlue(followed.at(0.5, 0.5)));
    CHECK(isBlue(followed_aside.at(0.75, 0.5)));

    if (failures == 0) {
        fs::remove_all(project);
        std::cout << "viewports : all checks passed" << std::endl;
    }
    return failures ? 1 : 0;
}
