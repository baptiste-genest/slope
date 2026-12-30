// A slide with a mesh is drawn without a window, then the program ends. It must not crash after main.
// With the argument "no_display", polyscope finds by itself that there is no screen.
#include "slope.h"
#include "polyscope/render/engine.h"
#include <filesystem>
#include <iostream>

slope::Slideshow show;

int main(int argc, char** argv) {
#ifndef __linux__
    // polyscope only has EGL on Linux, and init crashes on a machine without OpenGL
    std::cout << "SKIPPED: no EGL on this system" << std::endl;
    return 125;
#endif
    const bool no_display = argc > 1 && std::string(argv[1]) == "no_display";
    const auto dir = std::filesystem::temp_directory_path() / (no_display ? "slope_test_exit_no_display" : "slope_test_exit");
    std::filesystem::create_directories(dir);
    std::string project = dir.string();
    std::vector<std::string> args = {argv[0], "--project_path", project, "--shot", "0", "--shot_dir", project, "--resolution", "320x180"};
    if (!no_display)
        args.push_back("--hidden_window");
    std::vector<char*> list;
    for (auto& a : args)
        list.push_back(a.data());
    std::string backend;
    try {
        show.init("exit", (int)list.size(), list.data());
        backend = polyscope::render::engineBackendName;
    } catch (const std::exception& e) {
        std::cout << e.what() << std::endl;
    }
    if (backend != "openGL3_egl") {
        std::cout << "SKIPPED: no EGL" << std::endl;
        return 125;
    }
    auto mesh = slope::Mesh::Add({slope::vec(0, 0, 0), slope::vec(1, 0, 0), slope::vec(0, 1, 0)}, slope::Faces{{0, 1, 2}});
    show << slope::newFrame << mesh;
    show.run();
    return std::filesystem::exists(dir / "slide_0.png") ? 0 : 1;
}
