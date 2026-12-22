#ifndef GRAPHICSCARD_H
#define GRAPHICSCARD_H

#include <string>

namespace slope {

// A laptop with two GPUs runs on the slow one unless asked otherwise.
// While this lives, a window opens on the NVIDIA, unless the user chose a card through the environment. Linux only.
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

} // namespace slope

#endif // GRAPHICSCARD_H
