#ifndef NEWPROJECT_H
#define NEWPROJECT_H

#include "content/config/io.h"
#include <optional>
#include <string>
#include <vector>

namespace slope {

// The first launch of slope. When there is no deck, a window asks for a folder and creates one.
namespace NewProject {

// Command line of the program, the program included.
using Args = std::vector<std::string>;

// True when the program must open a window and has no deck to show.
bool needed(const Args& args, const path& deck_file);

// Opens the window. Returns the folder of the deck, or nothing when the user quits.
std::optional<path> ask(const Args& args, const path& deck_file);

// Writes the first deck in a folder, and creates the folder. Keeps a deck that exists. Returns the error, or an empty string.
std::string create(const path& folder, const path& deck_file);

// The same arguments with another project folder.
Args withFolder(const Args& args, const path& folder);

// Start of the command that opens the program, such as "python talk.py". Python sets it, and an empty one means that no command exists.
void setLauncher(const Args& launcher);

// Command that opens the same deck again, or an empty string.
std::string command(const Args& args);

} // namespace NewProject

} // namespace slope

#endif // NEWPROJECT_H
