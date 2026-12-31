// frames are sent to ffmpeg one by one, and a failure keeps the previous video
#include "content/config/ExternalTools.h"
#include "slides/output/VideoEncoder.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using namespace slope;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// red above, blue below, given bottom row first
static std::vector<unsigned char> frame(int w, int h) {
    std::vector<unsigned char> f(size_t(w) * h * 4, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            auto* p = &f[(size_t(y) * w + x) * 4];
            p[y < h / 2 ? 2 : 0] = 255;
            p[3] = 255;
        }
    return f;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    std::cout << "uses a POSIX shell, skipped on Windows" << std::endl;
    return 125;
#else
    const bool failure = argc > 1 && std::string(argv[1]) == "failure";
    const fs::path dir = fs::temp_directory_path() / (failure ? "slope_encoder_failure" : "slope_encoder");
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path video = dir / "my talk.mp4", partial = dir / "my talk.partial.mp4";
    std::ofstream(video) << "previous";

    if (failure) {
        // stops without reading anything
        setenv("SLOPE_FFMPEG", "false", 1);
        output::VideoEncoder encoder(video, 30);
        const auto f = frame(640, 360); // larger than the buffer of a pipe
        CHECK(!encoder.add(f, 640, 360));
        CHECK(!encoder.finish());
        CHECK(read(video) == "previous");
    } else {
        const std::string ffmpeg = "\"" + toolPath(Tool::FFmpeg) + "\"";
        if (std::system((ffmpeg + " -version > /dev/null 2>&1").c_str()) != 0) {
            std::cout << "no ffmpeg, skipped" << std::endl;
            return 125;
        }
        {
            output::VideoEncoder encoder(video, 30);
            CHECK(encoder.add(frame(64, 48), 64, 48));
            CHECK(!encoder.add(frame(32, 48), 32, 48));
            CHECK(!encoder.finish());
            CHECK(read(video) == "previous");
            CHECK(!fs::exists(partial));
        }
        {
            output::VideoEncoder encoder(video, 30);
            CHECK(encoder.add(frame(64, 48), 64, 48));
        } // never finished
        CHECK(read(video) == "previous");
        CHECK(!fs::exists(partial));

        // an odd size, which h264 refuses, loses one row and one column
        const int n = 10, w = 100, h = 64;
        output::VideoEncoder encoder(video, 30);
        for (int i = 0; i < n; i++)
            CHECK(encoder.add(frame(w + 1, h + 1), w + 1, h + 1));
        CHECK(encoder.finish());
        CHECK(!fs::exists(partial));

        const fs::path raw = dir / "frames.rgb";
        CHECK(std::system((ffmpeg + " -y -loglevel error -i \"" + video.string() + "\" -f rawvideo -pix_fmt rgb24 \"" + raw.string() + "\"").c_str()) == 0);
        const std::string pixels = read(raw);
        CHECK(pixels.size() == size_t(n) * w * h * 3);
        if (pixels.size() == size_t(n) * w * h * 3) {
            auto at = [&](int x, int y, int c) { return (unsigned char)pixels[(size_t(y) * w + x) * 3 + c]; };
            CHECK(at(50, 5, 0) > 200 && at(50, 5, 2) < 60);
            CHECK(at(50, 58, 2) > 200 && at(50, 58, 0) < 60);
        }
    }
    fs::remove_all(dir);
    if (failures)
        std::cerr << failures << " check(s) failed" << std::endl;
    return failures ? 1 : 0;
#endif
}
