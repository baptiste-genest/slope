#include "content/config/ExternalTools.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

#include <spdlog/spdlog.h>

#include "content/config/Options.h"

#ifdef _WIN32
#include <stdlib.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace slope {
namespace {

#ifdef _WIN32
constexpr char kPathSep = ';';
#else
constexpr char kPathSep = ':';
#endif

struct Spec {
    const char* env;
    std::string* hint;
    std::vector<std::string> names;
    const char* missing;
};

Spec spec(Tool t) {
    switch (t) {
    case Tool::PdfLatex:
        return {"SLOPE_PDFLATEX", &Options::PathToPDFLATEX, {"pdflatex"},
                "pdflatex was not found, so formulas cannot be drawn. Install TeX Live (MiKTeX on Windows) or set SLOPE_PDFLATEX to its path."};
    case Tool::Magick:
#ifdef _WIN32
        // System32 ships an unrelated convert.exe
        return {"SLOPE_MAGICK", &Options::PathToCONVERT, {"magick"},
#else
        return {"SLOPE_MAGICK", &Options::PathToCONVERT, {"magick", "convert"},
#endif
                "ImageMagick was not found, so formulas and the pdf export cannot be made. Install it or set SLOPE_MAGICK to its path."};
    case Tool::Ghostscript:
#ifdef _WIN32
        return {"SLOPE_GHOSTSCRIPT", &Options::PathToGHOSTSCRIPT, {"gswin64c", "gswin32c"},
#else
        return {"SLOPE_GHOSTSCRIPT", &Options::PathToGHOSTSCRIPT, {"gs"},
#endif
                "Ghostscript was not found, so ImageMagick cannot read the pdf of formulas. Install it or set SLOPE_GHOSTSCRIPT to its path."};
    case Tool::FFmpeg:
        return {"SLOPE_FFMPEG", &Options::PathToFFMPEG, {"ffmpeg"},
                "ffmpeg was not found, so videos cannot play. Install it or set SLOPE_FFMPEG to its path."};
    case Tool::FFprobe:
        return {"SLOPE_FFPROBE", &Options::PathToFFPROBE, {"ffprobe"},
                "ffprobe was not found, so videos cannot play. Install it with ffmpeg or set SLOPE_FFPROBE to its path."};
    }
    return {};
}

bool runnable(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec))
        return false;
#ifdef _WIN32
    return true;
#else
    return access(p.c_str(), X_OK) == 0;
#endif
}

std::optional<fs::path> inDir(const fs::path& dir, const std::string& name) {
    for (const char* ext : {"", ".exe"}) {
        const fs::path p = dir / (name + ext);
        if (runnable(p))
            return p;
    }
    return std::nullopt;
}

std::vector<fs::path> pathDirs() {
    std::vector<fs::path> dirs;
    const char* env = std::getenv("PATH");
    std::string s = env ? env : "";
    size_t start = 0;
    while (start <= s.size()) {
        const size_t end = std::min(s.find(kPathSep, start), s.size());
        if (end > start)
            dirs.emplace_back(s.substr(start, end - start));
        start = end + 1;
    }
    return dirs;
}

// subfolders of `parent` starting with `prefix`, the newest version first
std::vector<fs::path> versions(const fs::path& parent, const std::string& prefix) {
    std::vector<fs::path> found;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(parent, ec))
        if (e.is_directory(ec) && e.path().filename().string().rfind(prefix, 0) == 0)
            found.push_back(e.path());
    std::sort(found.rbegin(), found.rend());
    return found;
}

// where installers put these programs, which an app started from a desktop may not have in PATH
std::vector<fs::path> usualDirs() {
    std::vector<fs::path> dirs;
#ifdef _WIN32
    for (const char* var : {"ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"}) {
        const char* v = std::getenv(var);
        if (!v)
            continue;
        const fs::path base(v);
        dirs.push_back(base / "MiKTeX/miktex/bin/x64");
        dirs.push_back(base / "Programs/MiKTeX/miktex/bin/x64");
        for (const auto& d : versions(base, "ImageMagick"))
            dirs.push_back(d);
        for (const auto& d : versions(base / "gs", "gs"))
            dirs.push_back(d / "bin");
        dirs.push_back(base / "ffmpeg/bin");
    }
    for (const auto& year : versions("C:/texlive", "20"))
        for (const char* arch : {"windows", "win64", "win32"})
            dirs.push_back(year / "bin" / arch);
#else
    for (const char* d : {"/Library/TeX/texbin", "/opt/homebrew/bin", "/usr/local/bin", "/opt/local/bin", "/usr/bin", "/snap/bin"})
        dirs.emplace_back(d);
    for (const auto& year : versions("/usr/local/texlive", "20"))
        for (const auto& arch : versions(year / "bin", ""))
            dirs.push_back(arch);
#endif
    return dirs;
}

void addToPath(const fs::path& dir) {
    for (const auto& d : pathDirs())
        if (d == dir)
            return;
    const char* env = std::getenv("PATH");
    std::string value = env && *env ? std::string(env) + kPathSep + dir.string() : dir.string();
#ifdef _WIN32
    _putenv_s("PATH", value.c_str());
#else
    setenv("PATH", value.c_str(), 1);
#endif
}

std::optional<fs::path> find(const Spec& s) {
    if (const char* env = std::getenv(s.env); env && *env)
        return fs::path(env);
    const fs::path hint(*s.hint);
    if (hint.is_absolute() && runnable(hint))
        return hint;
    for (const auto& dirs : {pathDirs(), usualDirs()})
        for (const auto& name : s.names)
            for (const auto& dir : dirs)
                if (auto p = inDir(dir, name))
                    return p;
    return std::nullopt;
}

} // namespace

const std::string& toolPath(Tool tool) {
    static std::recursive_mutex mutex;
    static std::map<Tool, std::string> found;
    std::lock_guard lock(mutex);
    if (auto it = found.find(tool); it != found.end())
        return it->second;
    const Spec s = spec(tool);
    std::string result;
    if (auto p = find(s)) {
        if (p->has_parent_path())
            addToPath(p->parent_path());
        result = p->string();
    } else {
        spdlog::error("{}", s.missing);
        result = s.names.back();
    }
    // ImageMagick reads pdf through Ghostscript, which it looks for in PATH
    if (tool == Tool::Magick)
        toolPath(Tool::Ghostscript);
    return found[tool] = result;
}

} // namespace slope
