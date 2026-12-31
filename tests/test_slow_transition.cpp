// On a slow computer, a whole slide change can take place between two frames.
// The objects of the previous slide must still be hidden.
#include "slope.h"
#include "polyscope/render/engine.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

slope::Slideshow show;

int main(int, char** argv) {
#ifndef __linux__
    // polyscope only has EGL on Linux, and init crashes on a machine without OpenGL
    std::cout << "SKIPPED: no EGL on this system" << std::endl;
    return 125;
#endif
    const auto dir = std::filesystem::temp_directory_path() / "slope_test_slow_transition";
    std::filesystem::create_directories(dir);
    std::string project = dir.string();
    std::vector<std::string> args = {argv[0], "--project_path", project, "--shot", "0", "--shot_dir", project,
                                     "--resolution", "320x180", "--hidden_window"};
    std::vector<char*> list;
    for (auto& a : args)
        list.push_back(a.data());
    std::string backend;
    try {
        show.init("slow", (int)list.size(), list.data());
        backend = polyscope::render::engineBackendName;
    } catch (const std::exception& e) {
        std::cout << e.what() << std::endl;
    }
    if (backend != "openGL3_egl") {
        std::cout << "SKIPPED: no EGL" << std::endl;
        return 125;
    }

    const slope::Faces face{{0, 1, 2}};
    auto before = slope::Mesh::Add({slope::vec(0, 0, 0), slope::vec(1, 0, 0), slope::vec(0, 1, 0)}, face);
    auto after = slope::Mesh::Add({slope::vec(0, 0, 0), slope::vec(0, 0, 1), slope::vec(0, 1, 0)}, face);
    show << slope::newFrame << before << slope::newFrame << after;

    polyscope::state::userCallback = [] { show.play(); };
    auto draw = [](double seconds) {
        std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
        polyscope::frameTick();
    };
    draw(0);
    draw(1.2);
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "CHECK FAILED: " << what << std::endl;
            failures++;
        }
    };
    check(before->pc->isEnabled(), "the first slide shows its mesh");
    check(!after->pc->isEnabled(), "the first slide hides the mesh of the second one");

    show.nextFrame();
    draw(0);
    draw(1.2); // longer than the change
    draw(0);
    check(!before->pc->isEnabled(), "the mesh of the previous slide is hidden");
    check(after->pc->isEnabled(), "the mesh of the new slide is visible");
    polyscope::state::userCallback = nullptr;
    return failures;
}
