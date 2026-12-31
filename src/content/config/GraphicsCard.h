#ifndef GRAPHICSCARD_H
#define GRAPHICSCARD_H

#include <string>

namespace slope {

// A laptop with two GPUs runs on the slow one unless asked otherwise.
// While this lives, a window opens on the NVIDIA, unless the user chose a card through the environment.
// Linux only. On Windows the program exports two variables for the drivers, and web/shell.html asks the browser.
class PreferNvidia {
public:
    PreferNvidia();
    ~PreferNvidia();
    PreferNvidia(const PreferNvidia&) = delete;
    PreferNvidia& operator=(const PreferNvidia&) = delete;

private:
    bool asked = false;
};

// The card in use, once there is a window.
std::string graphicsCardName();

// Call it right after polyscope::init. Without a window, the driver is unloaded when the program ends,
// before polyscope deletes its objects, so they are deleted earlier.
void freeSceneBeforeDriver();

} // namespace slope

#endif // GRAPHICSCARD_H
