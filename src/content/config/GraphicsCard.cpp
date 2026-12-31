#include "content/config/GraphicsCard.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/opengl/gl_engine.h"
#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
// the NVIDIA and AMD drivers read these two in the program, and then use the fast card
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#ifdef __linux__
namespace {
constexpr const char* kOffload = "__NV_PRIME_RENDER_OFFLOAD";
constexpr const char* kVendor = "__GLX_VENDOR_LIBRARY_NAME";

bool hasLocalNvidia() {
    const char* display = std::getenv("DISPLAY");
    std::error_code ec;
    return display && display[0] == ':' && std::filesystem::exists("/proc/driver/nvidia/version", ec);
}
} // namespace

slope::PreferNvidia::PreferNvidia() {
    if (std::getenv(kOffload) || std::getenv(kVendor) || !hasLocalNvidia())
        return;
    setenv(kOffload, "1", 1);
    setenv(kVendor, "nvidia", 1);
    asked = true;
}

// the programs slope opens, such as the editor, keep the default card
slope::PreferNvidia::~PreferNvidia() {
    if (!asked)
        return;
    unsetenv(kOffload);
    unsetenv(kVendor);
}
#else
slope::PreferNvidia::PreferNvidia() {}
slope::PreferNvidia::~PreferNvidia() {}
#endif

std::string slope::graphicsCardName() {
    const auto* name = glGetString(GL_RENDERER);
    return name ? reinterpret_cast<const char*>(name) : "unknown";
}

void slope::freeSceneBeforeDriver() {
    // state::backend is empty when polyscope chooses by itself
    if (polyscope::render::engineBackendName != "openGL3_egl")
        return;
    // exit handlers run in reverse order, so this one runs before the one of the driver
    std::atexit([] {
        // not when the program already closed polyscope
        if (polyscope::isInitialized())
            polyscope::removeEverything();
    });
}
