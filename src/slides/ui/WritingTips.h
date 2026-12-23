#pragma once

#include "slides/deck/items/DeckText.h"
#include <filesystem>
#include <optional>

struct ImFont;

namespace slope {

/*
 * The Documentation panel of the file editor. It shows what you can write in the open file.
 * The texts are in src/docs, and the keys of each item come from the item registry.
 */
namespace WritingTips {

// True when the file has a panel.
bool available(const std::filesystem::path& file);

// Draws the panel of the file inside the current window. Code is drawn with the font mono at size px.
// `text` and `cursor` are the content of the editor. Returns the change asked by a click.
std::optional<DeckText::Edit> draw(const std::filesystem::path& file, const std::string& text, size_t cursor,
                                   ImFont* mono, float px);

} // namespace WritingTips

} // namespace slope
