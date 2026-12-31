#pragma once

#include <cstdio>
#include <filesystem>
#include <vector>

namespace slope::output {

// Sends frames to ffmpeg as they are drawn, so none is stored on disk.
// The video has a temporary name until finish(), so a failure keeps the previous one.
class VideoEncoder {
  public:
    VideoEncoder(const std::filesystem::path& file, int fps);
    // Without finish(), the unfinished video is removed.
    ~VideoEncoder();
    VideoEncoder(const VideoEncoder&) = delete;
    VideoEncoder& operator=(const VideoEncoder&) = delete;

    // RGBA, bottom row first. False once ffmpeg has stopped, or if the size changed.
    bool add(const std::vector<unsigned char>& rgba, int w, int h);
    // Waits for ffmpeg, then gives the video its final name. After a failed add(), only removes it.
    bool finish();

  private:
    bool start(int w, int h);
    int close();

    std::filesystem::path file, partial;
    int fps, width = 0, height = 0;
    FILE* pipe = nullptr;
    bool failed = false;
};

} // namespace slope::output
