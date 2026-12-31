#include "slides/output/VideoEncoder.h"
#include "content/config/ExternalTools.h"
#include "slides/output/Outputs.h"
#include <spdlog/spdlog.h>
#include <string>

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <signal.h>
#endif

namespace {

FILE* openPipe(const std::string& cmd) {
#ifdef __EMSCRIPTEN__
    (void)cmd;
    return nullptr; // no process to start in a browser
#elif defined(_WIN32)
    return _popen(("\"" + cmd + "\"").c_str(), "wb");
#else
    return popen(cmd.c_str(), "w");
#endif
}

int closePipe(FILE* pipe) {
#ifdef __EMSCRIPTEN__
    (void)pipe;
    return -1;
#elif defined(_WIN32)
    return _pclose(pipe);
#else
    return pclose(pipe);
#endif
}

// Writing to a stopped ffmpeg must return an error, not end the program.
struct IgnoreBrokenPipe {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
    struct sigaction before {};
    IgnoreBrokenPipe() {
        struct sigaction ignore {};
        ignore.sa_handler = SIG_IGN;
        sigaction(SIGPIPE, &ignore, &before);
    }
    ~IgnoreBrokenPipe() { sigaction(SIGPIPE, &before, nullptr); }
#else
    IgnoreBrokenPipe() {}
#endif
};

} // namespace

slope::output::VideoEncoder::VideoEncoder(const std::filesystem::path& file, int fps)
    : file(file), partial(file), fps(fps) {
    partial.replace_filename(file.stem().string() + ".partial" + file.extension().string());
}

slope::output::VideoEncoder::~VideoEncoder() {
    if (!pipe)
        return;
    close();
    std::error_code ignored;
    std::filesystem::remove(partial, ignored);
}

bool slope::output::VideoEncoder::start(int w, int h) {
    width = w;
    height = h;
    // yuv420p needs even sizes
    const std::string cmd = quote(toolPath(Tool::FFmpeg)) + " -y -loglevel error -f rawvideo -pixel_format rgba -video_size " + std::to_string(w) + "x" + std::to_string(h) + " -framerate " + std::to_string(fps) + " -i - -c:v libx264 -pix_fmt yuv420p -movflags +faststart" + " -vf \"vflip,scale=trunc(iw/2)*2:trunc(ih/2)*2\" " + quote(partial.string());
    pipe = openPipe(cmd);
    return pipe != nullptr;
}

bool slope::output::VideoEncoder::add(const std::vector<unsigned char>& rgba, int w, int h) {
    if (failed)
        return false;
    if (!pipe && !start(w, h)) {
        spdlog::error("could not start ffmpeg");
        failed = true;
        return false;
    }
    if (w != width || h != height || rgba.size() != size_t(w) * h * 4) {
        spdlog::error("the size of the frames changed during the recording");
        failed = true;
        return false;
    }
    const IgnoreBrokenPipe guard;
    failed = std::fwrite(rgba.data(), 1, rgba.size(), pipe) != rgba.size() || std::fflush(pipe) != 0;
    return !failed;
}

int slope::output::VideoEncoder::close() {
    const IgnoreBrokenPipe guard;
    const int status = closePipe(pipe);
    pipe = nullptr;
    return status;
}

bool slope::output::VideoEncoder::finish() {
    if (!pipe)
        return false;
    std::error_code error;
    if (close() != 0 || failed) {
        std::filesystem::remove(partial, error);
        return false;
    }
    std::filesystem::rename(partial, file, error);
    if (error)
        spdlog::error("could not write {}, {}", file.string(), error.message());
    return !error;
}
