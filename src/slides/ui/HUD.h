#pragma once

#include "content/core/StateInSlide.h"
#include "content/screen_primitives/text/Text.h"
#include "content/screen_primitives/layout/Placement.h"
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace slope {

// Information drawn over the slides, such as the slide number and the reload errors.
class HUD {
    std::vector<int> slide_numbers;
    std::vector<PrimitiveInSlide> slide_number_display;
    std::vector<bool> title_ends; // the next slide has another title
    std::string notice;
    TimeStamp notice_start;

public:
    // Number the HUD shows on slide i, from 1, or 0 for none.
    int number(size_t i) const { return i < slide_numbers.size() ? slide_numbers[i] + 1 : 0; }

    // Prepares the slide numbers for a deck of n_slides slides.
    // The slides from bonus_start on are not counted and show no number, -1 means none.
    void initialize(int n_slides, const std::function<std::string(int)>& get_title, int bonus_start = -1);
    // Draws the number of the current slide in the bottom right corner, unless it is a bonus slide.
    // It is underlined when the next slide has another title.
    void drawSlideNumber(size_t current_slide) const;
    // Draws the pause icon.
    void drawPaused() const;
    // Draws the progress of a pause, given the elapsed time and the total duration in seconds.
    void drawPauseIndicator(float elapsed, float duration) const;
    // Draws the name of the active gizmo mode.
    void drawGizmoMode(const std::string& what) const;
    // Shows a short message at the bottom of the slide for a moment.
    void notify(const std::string& text);
    void drawNotice() const;
    // Draws in the bottom left corner the files whose last reload failed.
    // Returns the file that was clicked, or an empty path.
    std::filesystem::path drawReloadErrors(const std::map<std::filesystem::path, std::string>& errors) const;
};

} // namespace slope
