#pragma once

#include "imgui.h"

#include <string>
#include <vector>

/*
 * The colors of the file editor, of the Documentation panel and of the window that creates a deck.
 * The user chooses the palette in the editor.
 */
namespace slope::theme {

// Colors of the selected palette.
inline ImVec4 Title, Background, Surface, Raised; // title bars, windows, fields, buttons
inline ImVec4 Hovered;                            // buttons and headers under the mouse
inline ImVec4 Text, Muted, Comment;
inline ImVec4 Cyan, Orange, Purple, Green, Pink, Yellow, Red;

// Names of the palettes, in the order of the menu.
const std::vector<std::string>& palettes();

// Index of the selected palette. It changes when the user selects another one.
int selected();

// Selects a palette and saves the choice in the cache of the project.
void select(int index);

// Reads the saved choice. Call it when the cache folder is known.
void load();

// Applies the theme. Call it before Begin of a window and call pop() after End. bg_alpha is between 0 and 1.
void push(float bg_alpha);

// Removes the theme.
void pop();

} // namespace slope::theme
