// external programs are found at run time, wherever they are installed
#include "content/config/ExternalTools.h"
#include "content/config/Options.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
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

static fs::path program(const fs::path& dir, const std::string& name) {
    fs::create_directories(dir);
    const fs::path p = dir / name;
    std::ofstream(p) << "#!/bin/sh\n";
    fs::permissions(p, fs::perms::owner_all);
    return p;
}

static bool inPath(const fs::path& dir) {
    const std::string path = std::getenv("PATH");
    return (":" + path + ":").find(":" + dir.string() + ":") != std::string::npos;
}

int main()
{
#ifdef _WIN32
    std::cout << "the fake programs are shell scripts, skipped on Windows" << std::endl;
    return 125;
#else
    const fs::path root = fs::temp_directory_path() / "slope_tools_test";
    fs::remove_all(root);

    // the variable comes first
    setenv("SLOPE_PDFLATEX", "/somewhere/pdflatex", 1);
    CHECK(toolPath(Tool::PdfLatex) == "/somewhere/pdflatex");

    // a build path that moved is skipped for PATH
    const fs::path magick = program(root / "in_path", "magick");
    setenv("PATH", (root / "in_path").c_str(), 1);
    Options::PathToCONVERT = "/moved/away/convert";
    // the build path of Ghostscript still exists, outside PATH, and joins it for ImageMagick
    const fs::path gs = program(root / "gs_dir", "gs");
    Options::PathToGHOSTSCRIPT = gs.string();
    CHECK(toolPath(Tool::Magick) == magick.string());
    CHECK(toolPath(Tool::Ghostscript) == gs.string());
    CHECK(inPath(root / "gs_dir"));

    // a build path that still exists is kept
    const fs::path ffmpeg = program(root / "build_dir", "ffmpeg");
    Options::PathToFFMPEG = ffmpeg.string();
    CHECK(toolPath(Tool::FFmpeg) == ffmpeg.string());
    CHECK(inPath(root / "build_dir"));

    fs::remove_all(root);
    if (failures)
        std::cerr << failures << " check(s) failed" << std::endl;
    return failures ? 1 : 0;
#endif
}
