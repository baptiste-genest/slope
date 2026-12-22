#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace slope {
class Slideshow;

// What a deck becomes when slope runs with an export option, one file each.
namespace output {

// One PDF page per settled slide (--export).
void pdf(Slideshow& show);
// A web page holding the deck and the project folder (--export_web).
void web(Slideshow& show);
// Stills taken through every slide change (--export_transitions).
void transitions(Slideshow& show);
// An mp4 of the whole deck (--record).
void video(Slideshow& show);
// One slide, or instants of it, with a status.json (--shot).
void shot(Slideshow& show);

// Writes <cache>/live.json when what the live window shows changed. Called each frame.
void liveStatus(const Slideshow& show);
// Removes live.json, once the window is closed.
void endLiveStatus();

// Draws what the show is set to and saves it, or only draws it when png is empty.
void capture(const std::filesystem::path& png);
// Draws what the show is set to, RGBA bottom row first.
std::vector<unsigned char> captureToBuffer();
std::string quote(const std::string& s);
std::string jsonString(const std::string& s);
// "slides" and "errors", the entries status.json and live.json share.
std::string slidesAndErrorsJson(const Slideshow& show);

} // namespace output
} // namespace slope
