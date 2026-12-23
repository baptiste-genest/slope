#ifndef SUNITEMS_H
#define SUNITEMS_H

#include "content/polyscope_primitives/Sun.h"
#include "extern/json.hpp"
#include <map>

namespace slope {

// Reads the "sun:" keys of a deck, on a slide or in "config:".
class SunItems {
public:
    // Clears the data of the previous build.
    void clear();
    // Reads the "sun:" of the config, which is a name, a map of shared settings, or null if there is none.
    void configure(const nlohmann::json& v);
    // Reads a "sun:" item. A new name also declares its params.
    Sun read(const nlohmann::json& item);

private:
    // Initial direction of each named sun.
    std::map<std::string, std::optional<vec>> suns;
};

} // namespace slope

#endif // SUNITEMS_H
