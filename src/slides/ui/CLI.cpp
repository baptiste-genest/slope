#include "slides/ui/CLI.h"

// #include "extern/CLI11.hpp"
#include "content/config/Options.h"
#include "content/config/io.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cassert>
#include <stdexcept>
#include <spdlog/spdlog.h>

int slope::parseCLI(int argc, char** argv) {
    using namespace slope;

    bool clear_cache = false;
    Options::ignore_cache = false;

    std::string resolution = "1920x1080";
    std::string data_path;
    int seed = -1;

    // Simple manual parsing
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        // std::stoi alone would end the program on a bad number with no word on which flag
        try {
            if (arg == "--clear_cache") {
                clear_cache = true;
            } else if (arg == "--ignore_cache") {
                Options::ignore_cache = true;
            } else if (arg == "--auto-suggest") {
                Options::AutoSuggest = true;
            } else if (arg == "--resolution" && i + 1 < argc) {
                resolution = argv[++i];
            } else if (arg == "--project_path" && i + 1 < argc) {
                Options::ProjectPath = argv[++i];
            } else if (arg == "--data_path" && i + 1 < argc) {
                data_path = argv[++i];
            } else if (arg == "--seed" && i + 1 < argc) {
                seed = std::stoi(argv[++i]);
            } else if (arg == "--hidden_window") {
                Options::HiddenWindow = true;
            } else if (arg == "--export") {
                Options::ExportMode = true;
            } else if (arg == "--export_transitions" && i + 1 < argc) {
                Options::ExportMode = true;
                Options::ExportTransitionSamples = std::stoi(argv[++i]);
            } else if (arg == "--record") {
                Options::ExportMode = true;
                Options::RecordMode = true;
            } else if (arg == "--fps" && i + 1 < argc) {
                Options::RecordFPS = std::stoi(argv[++i]);
            } else if (arg == "--record_dwell" && i + 1 < argc) {
                Options::RecordDwell = std::stod(argv[++i]);
            } else if (arg == "--shot" && i + 1 < argc) {
                // 7, 1,3,5, 2-6 or all for settled slides, 7@0,0.5,1 for instants after the change into 7
                Options::ExportMode = true;
                Options::ShotMode = true;
                const std::string spec = argv[++i];
                const size_t at = spec.find('@');
                const std::string slides = spec.substr(0, at);
                if (slides != "all") {
                    for (size_t from = 0; from <= slides.size();) {
                        const size_t comma = std::min(slides.find(',', from), slides.size());
                        const std::string item = slides.substr(from, comma - from);
                        const size_t dash = item.find('-', 1);
                        const int a = std::stoi(item.substr(0, dash));
                        const int b = dash == std::string::npos ? a : std::stoi(item.substr(dash + 1));
                        if (a < 0 || b < a)
                            throw std::invalid_argument("bad slide range");
                        for (int k = a; k <= b; k++)
                            Options::ShotSlides.push_back(k);
                        from = comma + 1;
                    }
                }
                if (at != std::string::npos && Options::ShotSlides.size() != 1)
                    throw std::invalid_argument("instants need one slide");
                for (size_t from = at; from != std::string::npos;) {
                    const size_t comma = spec.find(',', from + 1);
                    Options::ShotTimes.push_back(std::stod(spec.substr(from + 1, comma - from - 1)));
                    from = comma;
                }
                if (Options::ShotTimes.size() > 9)
                    throw std::invalid_argument("too many instants");
            } else if (arg == "--shot_dir" && i + 1 < argc) {
                Options::ShotDir = argv[++i];
            } else if (arg == "--export_web") {
                Options::ExportMode = true;
                Options::WebExport = path(argv[0]).stem().string();
            } else if (arg == "--check_labels") {
                Options::CheckLabels = true;
            } else if (arg == "--compile_shaders") {
                Options::CompileShadersOnly = true;
            } else if (arg == "--rehearse") {
                Options::Rehearse = true;
            } else if (arg == "--no_slide_numbers") {
                Options::HideSlideNumbers = true;
            } else {
                std::cerr << "Unknown or incomplete argument: " << arg << std::endl;
                return 1;
            }
        } catch (const std::logic_error&) {
            std::cerr << "invalid value \"" << argv[i] << "\" for " << arg << std::endl;
            return 1;
        }
    }

    // Required argument check
    if (Options::ProjectPath.empty()) {
        std::cerr << "--project_path is required\n";
        return 1;
    }
    if (!Options::WebExport.empty() && !data_path.empty()) {
        std::cerr << "--export_web packs the project folder only, it cannot be used with --data_path\n";
        return 1;
    }
    Options::ProjectPath = normalizedDir(Options::ProjectPath);

    slope::Options::ProjectViewsPath = normalizedDir(slope::path(slope::Options::ProjectPath) / "views");

    // absolute, or formatPath would read a cache file from inside the project
    // python -m slope has no program file, so its cache goes in the project
    const path program_folder = argv[0][0] ? path(argv[0]).parent_path() : path(Options::ProjectPath);
    slope::Options::CachePath = normalizedDir(std::filesystem::absolute(program_folder / "slope_cache"));

    // created upfront, a deck that writes to neither used to get no views/
    // ProjectDataPath is left alone, creating it would mask a typo'd path
    std::filesystem::create_directories(slope::Options::ProjectPath);
    std::filesystem::create_directories(slope::Options::ProjectViewsPath);
    std::filesystem::create_directories(slope::Options::CachePath);

    // every latex command redirects into the log, so it must be writable
    {
        std::error_code ec;
        path tmp = std::filesystem::temp_directory_path(ec);
        if (!ec)
            slope::Options::LogPath = (tmp / "slope.log").string();
    }
    std::ofstream(slope::Options::LogPath, std::ios::trunc);

    if (data_path.empty())
        slope::Options::ProjectDataPath = slope::Options::ProjectPath;
    else
        slope::Options::ProjectDataPath = data_path;

    if (seed == -1)
        srand(time(NULL));
    else {
        srand(seed);
    }

    if (clear_cache) {
        spdlog::info("clearing the latex cache");
        // only the compiled latex, the folder also holds editor settings and saved results
        std::error_code ec;
        std::vector<path> compiled;
        for (const auto& f : std::filesystem::directory_iterator(Options::CachePath, ec))
            if (const auto ext = f.path().extension(); ext == ".png" || ext == ".bl" || ext == ".lines")
                compiled.push_back(f.path());
        for (const auto& f : compiled)
            std::filesystem::remove(f, ec);
    }

    auto pos = resolution.find('x');
    try {
        if (pos == std::string::npos)
            throw std::invalid_argument("no x");
        Options::ScreenResolutionWidth = std::stoi(resolution.substr(0, pos));
        Options::ScreenResolutionHeight = std::stoi(resolution.substr(pos + 1));
    } catch (const std::logic_error&) {
        std::cerr << "invalid resolution \"" << resolution << "\", write WIDTHxHEIGHT" << std::endl;
        return 1;
    }
    if (Options::ScreenResolutionWidth <= 0 || Options::ScreenResolutionHeight <= 0) {
        std::cerr << "invalid resolution \"" << resolution << "\", write WIDTHxHEIGHT" << std::endl;
        return 1;
    }

    return 0; //ok
}
