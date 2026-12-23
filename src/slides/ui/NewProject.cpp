#include "slides/ui/NewProject.h"
#include "content/config/Options.h"
#include "slides/ui/EditorTheme.h"

#include "imgui.h"
#include "polyscope/polyscope.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>

namespace slope::NewProject {

namespace {

namespace fs = std::filesystem;

std::optional<Args>& launcher() {
    static std::optional<Args> l;
    return l;
}

bool hasDisplay() {
#ifdef __linux__
    return std::getenv("DISPLAY") || std::getenv("WAYLAND_DISPLAY");
#else
    return true;
#endif
}

std::string valueOf(const Args& args, const std::string& flag) {
    for (size_t i = 1; i + 1 < args.size(); i++)
        if (args[i] == flag)
            return args[i + 1];
    return "";
}

path home() {
#ifdef _WIN32
    const char* h = std::getenv("USERPROFILE");
#else
    const char* h = std::getenv("HOME");
#endif
    std::error_code ec;
    return h ? path(h) : fs::current_path(ec);
}

bool isFolder(const path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

// Folders inside a folder, without the hidden ones.
std::vector<std::string> foldersIn(const path& p) {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto it = fs::directory_iterator(p, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code ignored;
        const std::string name = it->path().filename().string();
        if (it->is_directory(ignored) && !name.starts_with('.'))
            out.push_back(name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string quoted(const std::string& s) {
#ifdef _WIN32
    return s.find_first_of(" &()'") == std::string::npos ? s : "\"" + s + "\"";
#else
    if (s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-./=:,+@") == std::string::npos && !s.empty())
        return s;
    std::string out = "'";
    for (char c : s)
        out += c == '\'' ? "'\\''" : std::string(1, c);
    return out + "'";
#endif
}

// Text field that fills a string.
bool textField(const char* id, const char* hint, std::string& s, ImGuiInputTextFlags flags = 0) {
    char buffer[2048];
    s.resize(std::min(s.size(), sizeof(buffer) - 1));
    std::copy(s.begin(), s.end(), buffer);
    buffer[s.size()] = 0;
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool done = ImGui::InputTextWithHint(id, hint, buffer, sizeof(buffer), flags);
    s = buffer;
    return done;
}

// The window that asks for the folder.
class Browser {
public:
    Browser(path start, std::string name, path deck) : deck_file(std::move(deck)), new_folder(std::move(name)) { go(start); }

    std::optional<path> chosen;

    void draw() {
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.5f);
        const float line = ImGui::GetFrameHeightWithSpacing();
        ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(std::min(screen.x * 0.9f, 32 * line), std::min(screen.y * 0.9f, 24 * line)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.8f * line, 0.6f * line));
        theme::push(1.f);
        ImGui::Begin("New talk", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
        ImGui::TextWrapped("Welcome to slope. Your slides are written in a file named %s. Choose where to create it.", deck_file.string().c_str());
        ImGui::Spacing();

        if (textField("##folder", "folder", typed, ImGuiInputTextFlags_EnterReturnsTrue) && isFolder(typed))
            go(typed);
        ImGui::BeginChild("folders", ImVec2(0, -4.2f * line), ImGuiChildFlags_Borders);
        path next;
        if (folder.has_parent_path() && folder != folder.parent_path() && ImGui::Selectable(".."))
            next = folder.parent_path();
        for (const auto& f : folders)
            if (ImGui::Selectable((f + "/").c_str()))
                next = folder / f;
        ImGui::EndChild();
        if (!next.empty())
            go(next);

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("New folder");
        ImGui::SameLine();
        textField("##name", "leave it empty to use the folder above", new_folder);

        const path target = (new_folder.empty() ? folder : folder / new_folder).lexically_normal();
        const path deck = target / deck_file;
        std::error_code ec;
        const bool exists = fs::exists(deck, ec);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
        ImGui::TextWrapped("%s", (exists && !chosen ? "This folder already has a deck." : chosen ? deck.string() : "slope will create " + deck.string()).c_str());
        ImGui::PopStyleColor();
        if (!error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::Red);
            ImGui::TextWrapped("%s", error.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::Spacing();
        if (chosen) {
            ImGui::TextUnformatted("Opening the deck. The first time, LaTeX needs a few seconds.");
            frames_left--;
        } else if (ImGui::Button(exists ? "Open the deck" : "Create the deck")) {
            error = create(target, deck_file);
            if (error.empty())
                chosen = target;
        }
        bool quit = false;
        if (!chosen) {
            ImGui::SameLine();
            quit = ImGui::Button("Quit");
        }
        ImGui::End();
        theme::pop();
        ImGui::PopStyleVar();
        ImGui::PopFont();
        if (frames_left == 0 || quit)
            polyscope::unshow();
    }

private:
    void go(const path& p) {
        std::error_code ec;
        const path full = fs::weakly_canonical(p, ec);
        folder = ec ? p : full;
        typed = folder.string();
        folders = foldersIn(folder);
        error.clear();
    }

    path folder, deck_file;
    // The message needs some frames to be on the screen before the window stops.
    int frames_left = 3;
    std::string typed, new_folder, error;
    std::vector<std::string> folders;
};

} // namespace

bool needed(const Args& args, const path& deck_file) {
#ifdef __EMSCRIPTEN__
    return false;
#endif
    // the other options make a file without a window, or are errors that parseCLI reports
    static const std::set<std::string> flags = {"--clear_cache", "--ignore_cache", "--auto-suggest", "--rehearse", "--no_slide_numbers"};
    static const std::set<std::string> with_value = {"--project_path", "--data_path", "--resolution", "--seed"};
    for (size_t i = 1; i < args.size(); i++) {
        if (with_value.count(args[i]) && i + 1 < args.size())
            i++;
        else if (!flags.count(args[i]))
            return false;
    }
    if (deck_file.is_absolute() || !hasDisplay())
        return false;
    const std::string data = valueOf(args, "--data_path");
    const std::string folder = data.empty() ? valueOf(args, "--project_path") : data;
    std::error_code ec;
    return folder.empty() || (data.empty() && !fs::exists(path(folder) / deck_file, ec));
}

std::optional<path> ask(const Args& args, const path& deck_file) {
    // starts in the folder of the command line, or in its first parent that exists
    path start = valueOf(args, "--project_path");
    std::string name;
    if (start.empty()) {
        start = home();
        name = "my_talk";
    } else {
        std::error_code ec;
        start = fs::weakly_canonical(fs::absolute(start, ec), ec);
        path missing;
        while (!isFolder(start) && start.has_parent_path() && start != start.parent_path()) {
            missing = missing.empty() ? start.filename() : start.filename() / missing;
            start = start.parent_path();
        }
        name = missing.string();
    }

    Browser browser(start, name, deck_file);
    const bool gui = polyscope::options::buildGui, hide = polyscope::options::hideWindowAfterShow;
    polyscope::options::buildGui = false;
    polyscope::options::groundPlaneEnabled = false;
    polyscope::options::hideWindowAfterShow = false;
    polyscope::state::userCallback = [&browser] { browser.draw(); };
    polyscope::show();
    polyscope::state::userCallback = nullptr;
    polyscope::options::buildGui = gui;
    polyscope::options::hideWindowAfterShow = hide;
    return browser.chosen;
}

std::string create(const path& folder, const path& deck_file) {
    std::error_code ec;
    const path deck = folder / deck_file;
    if (fs::exists(deck, ec))
        return "";
    fs::create_directories(deck.parent_path(), ec);
    if (ec)
        return "slope cannot create " + folder.string() + ". " + ec.message() + ".";
    fs::copy_file(path(Options::DocPath) / "new" / "deck.yaml", deck, ec);
    if (ec)
        return "slope cannot write " + deck.string() + ". " + ec.message() + ".";
    return "";
}

Args withFolder(const Args& args, const path& folder) {
    Args out = args;
    for (size_t i = 1; i + 1 < out.size(); i++)
        if (out[i] == "--project_path") {
            out[i + 1] = folder.string();
            return out;
        }
    out.push_back("--project_path");
    out.push_back(folder.string());
    return out;
}

void setLauncher(const Args& l) { launcher() = l; }

std::string command(const Args& args) {
    Args all;
    if (launcher()) {
        if (launcher()->empty())
            return "";
        all = *launcher();
    } else {
        // a program found in the PATH has no folder in its name
        const path program = args[0];
        std::error_code ec;
        all = {program.has_parent_path() ? fs::absolute(program, ec).lexically_normal().string() : args[0]};
    }
    all.insert(all.end(), args.begin() + 1, args.end());
    std::string out;
    for (const auto& a : all)
        out += (out.empty() ? "" : " ") + quoted(a);
    return out;
}

} // namespace slope::NewProject
