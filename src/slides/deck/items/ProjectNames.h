#ifndef PROJECTNAMES_H
#define PROJECTNAMES_H

#include <string>
#include <vector>

namespace slope {

// Names that already exist in the project, which the Documentation panel suggests.
namespace ProjectNames {

// Names of a kind, sorted. `deck` is the text of the open deck.
//   items, suns, boards            names written in the deck
//   labels, transforms, cameras    files of the views folder
//   objects                        objects registered in C++ or Python
//   params, colors, snippets       names from the Tuner and from the Lua files
//   images, videos, meshes...      files of the project
std::vector<std::string> list(const std::string& kind, const std::string& deck);
// True when `list` knows this kind.
bool known(const std::string& kind);

// Sets the names of the registered objects. The deck calls it at every build.
void setObjects(std::vector<std::string> names);

} // namespace ProjectNames

} // namespace slope

#endif // PROJECTNAMES_H
