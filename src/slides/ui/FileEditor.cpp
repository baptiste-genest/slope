#include "slides/ui/FileEditor.h"
#include "slides/ui/WritingTips.h"
#include "slides/ui/EditorTheme.h"

#include "content/screen_primitives/gpu/Shader.h"
#include "content/screen_primitives/text/Code.h"
#include "content/screen_primitives/text/Algorithm.h"
#include "content/authoring/Snippet.h"
#include "content/screen_primitives/text/LateX.h"
#include "content/config/ReloadErrors.h"
#include "content/config/Options.h"
#include "content/screen_primitives/layout/Anchor.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <spdlog/spdlog.h>

#include <algorithm>
#include <optional>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <functional>
#include <string_view>

namespace slope {

namespace {

constexpr float kBasePx = 16.f; // editor font size at text_scale 1
constexpr float kTipsWidth = 380.f;
constexpr int kBgAlpha = 235; // the slide stays faintly visible behind the text

// A background color with this opacity.
ImU32 seen(ImVec4 c) {
    c.w = kBgAlpha / 255.f;
    return ImGui::ColorConvertFloat4ToU32(c);
}

std::vector<std::filesystem::path>& extras() {
    static std::vector<std::filesystem::path> v;
    return v;
}

struct LineRequest {
    std::filesystem::path file;
    int line = 0;
    bool asked = false;
    slope::TimeStamp when = slope::Time::now();
};
std::optional<LineRequest>& requestedLine() {
    static std::optional<LineRequest> r;
    return r;
}
// When this editor last saved a file, so an error can tell its own reload from another editor's.
std::optional<slope::TimeStamp>& lastSave() {
    static std::optional<slope::TimeStamp> t;
    return t;
}

std::filesystem::path normalized(const std::filesystem::path& p) {
    std::error_code ec;
    auto v = std::filesystem::weakly_canonical(p, ec);
    return ec ? p : v;
}

std::string modNames(int mods) {
    std::string out;
    auto add = [&](int bit, const char* name) {
        if (mods & bit) out += (out.empty() ? "" : "+") + std::string(name);
    };
    add(ImGuiMod_Ctrl, "Ctrl");
    add(ImGuiMod_Shift, "Shift");
    add(ImGuiMod_Alt, "Alt");
    add(ImGuiMod_Super, "Super");
    return out.empty() ? "no modifier" : out;
}

std::string shortName(const std::filesystem::path& p) {
    auto parent = p.parent_path().filename();
    return parent.empty() ? p.filename().string()
                          : (parent / p.filename()).string();
}

struct OutlineEntry {
    std::string text;
    int offset; // start of its line in the buffer
    int frame;  // its index among the frames, -1 for a top-level key
};

// top-level keys, and each frame named by its first title
std::vector<OutlineEntry> deckOutline(const std::string& buf) {
    std::vector<OutlineEntry> out;
    int frames = 0;
    int untitled = -1; // the last frame, until its title is seen
    for (size_t b = 0; b <= buf.size();) {
        size_t e = buf.find('\n', b);
        if (e == std::string::npos)
            e = buf.size();
        std::string_view line(buf.data() + b, e - b);
        const size_t n = line.find_first_not_of(" \t\r");
        if (n != std::string_view::npos) {
            std::string_view rest = line.substr(n);
            while (!rest.empty() && (rest.back() == '\r' || rest.back() == ' '))
                rest.remove_suffix(1);
            if (n == 0 && rest[0] != '#' && rest[0] != '-' && rest.find(':') != std::string_view::npos) {
                out.push_back({std::string(rest.substr(0, rest.find(':'))), int(b), -1});
                untitled = -1;
            } else if (rest.starts_with("- frame:")) {
                ++frames;
                out.push_back({std::to_string(frames) + "  (untitled)", int(b), frames - 1});
                untitled = int(out.size()) - 1;
            } else if (untitled >= 0 && rest.starts_with("- title:")) {
                std::string_view t = rest.substr(8);
                t.remove_prefix(std::min(t.find_first_not_of(' '), t.size()));
                if (t.size() >= 2 && (t.front() == '"' || t.front() == '\'') && t.back() == t.front())
                    t = t.substr(1, t.size() - 2);
                if (!t.empty())
                    out[untitled].text = std::to_string(frames) + "  " + std::string(t);
                untitled = -1;
            }
        }
        b = e + 1;
    }
    return out;
}

} // namespace

void FileEditor::registerExtra(const std::filesystem::path& p) {
    auto v = normalized(p);
    auto& e = extras();
    if (std::find(e.begin(), e.end(), v) == e.end())
        e.push_back(v);
}

void FileEditor::showLine(const std::filesystem::path& p, int line) {
    requestedLine() = LineRequest{normalized(p), line};
}

void FileEditor::refreshFileList() {
    std::vector<std::filesystem::path> all;
    // the shader stdlib is slope's own, a shader including it does not make it the author's
    const auto stdlib = normalized(Options::ShaderPath);
    auto inStdlib = [&](const std::filesystem::path& p) {
        auto [s, f] = std::mismatch(stdlib.begin(), stdlib.end(), p.begin(), p.end());
        return s == stdlib.end() || (s->empty() && std::next(s) == stdlib.end());
    };
    // normalised so every registry compares equal to `current`
    auto add = [&](const std::vector<std::filesystem::path>& v) {
        for (const auto& raw : v) {
            auto p = normalized(raw);
            if (inStdlib(p))
                continue;
            if (std::find(all.begin(), all.end(), p) == all.end())
                all.push_back(p);
        }
    };
    add(Shader::WatchedFiles());
    add(Snippet::WatchedFiles());
    add(Code::WatchedFiles());
    add(Algorithm::WatchedFiles());
    add(Latex::WatchedFiles());
    add(extras());
    add(ReloadErrors::missingFiles());

    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
        return a.filename() < b.filename();
    });
    files = std::move(all);
    missing.clear();
    for (const auto& p : files) {
        std::error_code ec;
        if (!std::filesystem::exists(p, ec))
            missing.insert(p);
    }
}

void FileEditor::requestOpen(const std::filesystem::path& raw) {
    // the list and the reload errors are keyed by canonical paths
    const auto p = normalized(raw);
    if (p == current)
        return;
    if (dirty) {
        pending = Pending::Switch;
        pending_file = p;
        return;
    }
    openFile(p);
}

void FileEditor::openFile(const std::filesystem::path& p) {
    current = p;
    loadFromDisk();
}

void FileEditor::loadFromDisk() {
    load_failed = false;
    dirty = false;
    save_error.clear();
    buffer.clear();
    widget_reload = true;
    indent_pending = false;
    pending_insert.clear();
    comment_pending = false;
    pending_edit.reset();
    cursor = 0;
    jump_to = -1;
    scroll_line = -1;
    hl_hash = 0;
    runs.clear();
    if (current.empty())
        return;

    std::ifstream f(current, std::ios::binary);
    if (!f) {
        load_failed = true;
        return;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    buffer = ss.str();

    std::error_code ec;
    disk_mtime = std::filesystem::last_write_time(current, ec);

    std::string ext = current.extension().string();
    if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);
    const auto& lang = CodeLanguage::ForExtension(ext);
    language = lang.valid() ? lang.name : std::string();
}

bool FileEditor::changedOnDisk() const {
    if (current.empty())
        return false;
    std::error_code ec;
    auto t = std::filesystem::last_write_time(current, ec);
    return !ec && t != disk_mtime;
}

// The CodeStyle of Code is chosen for a slide, so the editor has its own colors.
const CodeStyle& FileEditor::editorStyle() {
    static CodeStyle c;
    static int palette = -1;
    if (palette == theme::selected())
        return c;
    palette = theme::selected();
    auto color = [](const ImVec4& v) { return Color(v.x, v.y, v.z); };
    c.text = c.variable = color(theme::Text);
    c.keyword = c.preproc = c.op = color(theme::Pink);
    c.type = color(theme::Cyan);
    c.comment = color(theme::Comment);
    c.literal = color(theme::Yellow);
    c.function = color(theme::Green);
    c.constant = color(theme::Purple);
    return c;
}

void FileEditor::rehighlight() {
    if (language.empty()) {
        runs.clear();
        return;
    }
    // the palette is in the hash, because the runs keep their colors
    std::size_t h = std::hash<std::string>{}(buffer) + std::size_t(theme::selected());
    if (h == hl_hash) return;
    hl_hash = h;
    runs = Code::HighlightRuns(buffer, CodeLanguage::ForName(language), editorStyle());
}

// written aside then renamed, so a failed write never truncates the original
bool FileEditor::saveToDisk() {
    namespace fs = std::filesystem;
    if (current.empty())
        return false;
    save_error.clear();

    fs::path tmp = current;
    tmp += ".slope-save";
    std::error_code ec;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (f) {
            f.write(buffer.data(), std::streamsize(buffer.size()));
            f.close();
        }
        if (!f) {
            save_error = "could not write " + tmp.string();
            fs::remove(tmp, ec);
            spdlog::error("[file-editor] {}", save_error);
            return false;
        }
    }

    const auto st = fs::status(current, ec);
    if (!ec && fs::exists(st))
        fs::permissions(tmp, st.permissions(), ec);
    fs::rename(tmp, current, ec);
    if (ec) {
        save_error = "could not replace " + current.string() + ": " + ec.message();
        std::error_code ignored;
        fs::remove(tmp, ignored);
        spdlog::error("[file-editor] {}", save_error);
        return false;
    }

    disk_mtime = fs::last_write_time(current, ec);
    dirty = false;
    lastSave() = Time::now();
    spdlog::info("[file-editor] saved {}", current.string());
    return true;
}

void FileEditor::drawPendingPopup() {
    const char* title = "Unsaved changes##file-editor";
    if (pending == Pending::None)
        return;
    if (!ImGui::IsPopupOpen(title))
        ImGui::OpenPopup(title);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    const std::string name = current.filename().string();
    auto done = [&] { pending = Pending::None; ImGui::CloseCurrentPopup(); };

    switch (pending) {
    case Pending::Switch:
        ImGui::Text("%s has unsaved changes.", name.c_str());
        if (changedOnDisk())
            ImGui::TextColored(theme::Cyan, "The file also changed on the disk. If you save, that change is lost.");
        if (ImGui::Button("Save")) {
            if (saveToDisk()) openFile(pending_file);
            done();
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard")) {
            openFile(pending_file);
            done();
        }
        break;
    case Pending::Reload:
        ImGui::Text("Discard your changes to %s and reload it from disk?", name.c_str());
        if (ImGui::Button("Reload")) {
            loadFromDisk();
            done();
        }
        break;
    case Pending::Overwrite:
        ImGui::Text("%s changed on disk since it was loaded.", name.c_str());
        if (ImGui::Button("Overwrite")) {
            saveToDisk();
            done();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reload from disk")) {
            loadFromDisk();
            done();
        }
        break;
    case Pending::None:
        break;
    }
    if (pending != Pending::None) {
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            done();
    }
    ImGui::EndPopup();
}

bool FileEditor::isYaml() const {
    const auto ext = current.extension();
    return ext == ".yaml" || ext == ".yml";
}

// the previous line's indentation, one level deeper in yaml after "- " or a trailing ":"
std::string FileEditor::indentAfter(const char* buf, int cursor) const {
    const int end = std::max(0, cursor - 1);
    int begin = end;
    while (begin > 0 && buf[begin - 1] != '\n')
        --begin;
    const std::string_view line(buf + begin, size_t(end - begin));
    const size_t n = line.find_first_not_of(" \t");
    std::string indent(line.substr(0, n == std::string_view::npos ? line.size() : n));
    if (!isYaml() || n == std::string_view::npos)
        return indent;

    std::string_view rest = line.substr(n);
    while (!rest.empty() && (rest.back() == ' ' || rest.back() == '\t' || rest.back() == '\r'))
        rest.remove_suffix(1);
    if (rest == "-" || rest.starts_with("- "))
        indent += "  ";
    if (rest.ends_with(":") || rest.ends_with(": |") || rest.ends_with(": >"))
        indent += "  ";
    return indent;
}

std::string FileEditor::commentMarker() const {
    std::string ext = current.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (ext == ".yaml" || ext == ".yml" || ext == ".py" || ext == ".sh" || ext == ".cmake")
        return "#";
    if (ext == ".lua")
        return "--";
    if (ext == ".tex" || ext == ".sty")
        return "%";
    if (ext == ".glsl" || ext == ".frag" || ext == ".vert" || ext == ".comp" || ext == ".geom" || ext == ".c" || ext == ".h" || ext == ".cpp" || ext == ".hpp" || ext == ".js")
        return "//";
    return "";
}

// Applies to every line that the selection touches, or to the line of the caret.
// The lines are uncommented when all of them are already commented.
void FileEditor::toggleComment(ImGuiInputTextCallbackData* d) const {
    const std::string m = commentMarker();
    if (m.empty())
        return;
    const bool had_selection = d->SelectionStart != d->SelectionEnd;
    int a = std::min(d->SelectionStart, d->SelectionEnd);
    int b = std::max(d->SelectionStart, d->SelectionEnd);
    if (!had_selection)
        a = b = d->CursorPos;
    // a selection ending at a line start leaves that line alone
    if (b > a && d->Buf[b - 1] == '\n')
        --b;

    auto lineStart = [&](int p) { while (p > 0 && d->Buf[p - 1] != '\n') --p; return p; };
    auto lineEnd = [&](int p) { while (p < d->BufTextLen && d->Buf[p] != '\n') ++p; return p; };
    auto indentOf = [&](int s) { int i = s; while (i < d->BufTextLen && (d->Buf[i] == ' ' || d->Buf[i] == '\t')) ++i; return i - s; };

    std::vector<int> starts;
    for (int s = lineStart(a);;) {
        starts.push_back(s);
        const int e = lineEnd(s);
        if (e >= b || e >= d->BufTextLen)
            break;
        s = e + 1;
    }

    bool all = true, any = false;
    int min_indent = INT_MAX;
    for (int s : starts) {
        const int ind = indentOf(s);
        if (s + ind == lineEnd(s))
            continue; // blank lines are left as they are
        any = true;
        min_indent = std::min(min_indent, ind);
        if (std::string_view(d->Buf + s + ind, size_t(lineEnd(s) - s - ind)).substr(0, m.size()) != m)
            all = false;
    }
    if (!any)
        return;

    const int first = starts.front();
    const int last_end = lineEnd(starts.back());
    const int caret = d->CursorPos;
    int delta = 0;
    // bottom up, so the lines still to edit keep their offsets
    for (auto it = starts.rbegin(); it != starts.rend(); ++it) {
        const int s = *it;
        const int ind = indentOf(s);
        if (s + ind == lineEnd(s))
            continue;
        if (all) {
            int n = int(m.size());
            if (d->Buf[s + ind + n] == ' ')
                ++n;
            d->DeleteChars(s + ind, n);
            delta -= n;
        } else {
            const std::string ins = m + " ";
            d->InsertChars(s + min_indent, ins.c_str());
            delta += int(ins.size());
        }
    }
    if (had_selection) {
        d->SelectionStart = first;
        d->SelectionEnd = d->CursorPos = last_end + delta;
    } else {
        d->CursorPos = std::clamp(caret + delta, first, d->BufTextLen);
        d->SelectionStart = d->SelectionEnd = d->CursorPos;
    }
}

// like toggleComment, but widens/narrows the indent instead of a comment marker
void FileEditor::indentSelection(ImGuiInputTextCallbackData* d, bool dedent) const {
    constexpr int width = 2; // spaces per indent level, matches yaml's own

    if (d->SelectionStart == d->SelectionEnd) {
        if (dedent)
            return; // nothing sensible to remove without a selection
        const std::string ins(width, ' ');
        const int at = d->CursorPos;
        d->InsertChars(at, ins.c_str());
        d->CursorPos = d->SelectionStart = d->SelectionEnd = at + int(ins.size());
        return;
    }

    int a = std::min(d->SelectionStart, d->SelectionEnd);
    int b = std::max(d->SelectionStart, d->SelectionEnd);
    if (b > a && d->Buf[b - 1] == '\n')
        --b;

    auto lineStart = [&](int p) { while (p > 0 && d->Buf[p - 1] != '\n') --p; return p; };
    auto lineEnd = [&](int p) { while (p < d->BufTextLen && d->Buf[p] != '\n') ++p; return p; };

    std::vector<int> starts;
    for (int s = lineStart(a);;) {
        starts.push_back(s);
        const int e = lineEnd(s);
        if (e >= b || e >= d->BufTextLen)
            break;
        s = e + 1;
    }

    const int first = starts.front();
    const int last_end = lineEnd(starts.back());
    int delta = 0;
    // bottom up, so the lines still to edit keep their offsets
    for (auto it = starts.rbegin(); it != starts.rend(); ++it) {
        const int s = *it;
        if (dedent) {
            int n = 0;
            while (n < width && s + n < d->BufTextLen && (d->Buf[s + n] == ' ' || d->Buf[s + n] == '\t'))
                ++n;
            if (n == 0)
                continue;
            d->DeleteChars(s, n);
            delta -= n;
        } else {
            const std::string ins(width, ' ');
            d->InsertChars(s, ins.c_str());
            delta += int(ins.size());
        }
    }
    d->SelectionStart = first;
    d->SelectionEnd = d->CursorPos = last_end + delta;
}

// a shader gets the smallest body that compiles, so creating it is not an error
bool FileEditor::createFile() {
    namespace fs = std::filesystem;
    save_error.clear();
    std::error_code ec;
    fs::create_directories(current.parent_path(), ec);
    std::string ext = current.extension().string();
    // the smallest shader that shows something
    const bool shader = ext == ".glsl" || ext == ".frag" || ext == ".fs";
    const std::string starter = shader           ? "void main() {\n    fragColor = vec4(iUV(), 0.0, 1.0);\n}\n"
                                : ext == ".json" ? "{}\n"
                                                 : "";
    {
        std::ofstream f(current, std::ios::binary);
        if (f) {
            f << starter;
            f.close();
        }
        if (!f) {
            save_error = "could not create " + current.string();
            spdlog::error("[file-editor] {}", save_error);
            return false;
        }
    }
    missing.erase(current);
    spdlog::info("[file-editor] created {}", current.string());
    loadFromDisk();
    return true;
}

int FileEditor::inputCallback(ImGuiInputTextCallbackData* data) {
    auto* self = static_cast<FileEditor*>(data->UserData);
    switch (data->EventFlag) {
    case ImGuiInputTextFlags_CallbackResize:
        // lets ImGui grow the std::string in place, the trick imgui_stdlib uses
        self->buffer.resize(data->BufTextLen);
        data->Buf = self->buffer.data();
        break;
    case ImGuiInputTextFlags_CallbackCharFilter:
        // Enter only, a pasted newline keeps the text as it came
        if (data->EventChar == '\n' && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
            self->indent_pending = true;
            self->enter_handled = true;
        } else if (data->EventChar == '\t') {
            // A tab character is never inserted. indentSelection adds spaces below.
            self->tab_pending = true;
            return 1;
        }
        break;
    case ImGuiInputTextFlags_CallbackAlways:
        // ImGui refuses Enter while it believes a modifier is held, so the newline is made here
        if (self->enter_raw && !self->enter_handled) {
            self->enter_raw = false;
            if (data->SelectionStart != data->SelectionEnd) {
                const int a = std::min(data->SelectionStart, data->SelectionEnd);
                data->DeleteChars(a, std::abs(data->SelectionEnd - data->SelectionStart));
                data->CursorPos = a;
            }
            const int at = data->CursorPos;
            data->InsertChars(at, "\n");
            data->CursorPos = data->SelectionStart = data->SelectionEnd = at + 1;
            self->indent_pending = true;
            const int mods = ImGui::GetIO().KeyMods;
            if (mods != self->logged_mods) {
                self->logged_mods = mods;
                spdlog::warn("[file-editor] ImGui dropped Enter ({} held for it), newline inserted by hand",
                             modNames(mods));
            }
        }
        if (self->comment_pending) {
            self->comment_pending = false;
            self->toggleComment(data);
        }
        if (self->pending_edit) {
            const DeckText::Edit e = *self->pending_edit;
            self->pending_edit.reset();
            const int begin = std::min(int(e.begin), data->BufTextLen), end = std::min(int(e.end), data->BufTextLen);
            data->DeleteChars(begin, end - begin);
            data->InsertChars(begin, e.text.c_str());
            data->CursorPos = data->SelectionStart = data->SelectionEnd = begin + int(e.text.size());
        }
        if (self->jump_to >= 0) {
            data->CursorPos = data->SelectionStart = data->SelectionEnd = std::min(self->jump_to, data->BufTextLen);
            int line = 0;
            for (int i = 0; i < data->CursorPos; ++i)
                line += data->Buf[i] == '\n';
            self->scroll_line = line;
            self->jump_to = -1;
        }
        if (self->tab_pending) {
            self->tab_pending = false;
            self->indentSelection(data, false);
        }
        if (self->shift_tab_pending) {
            self->shift_tab_pending = false;
            self->indentSelection(data, true);
        }
        if (self->indent_pending) {
            self->indent_pending = false;
            const std::string indent = self->indentAfter(data->Buf, data->CursorPos);
            if (!indent.empty()) {
                const int at = data->CursorPos;
                data->InsertChars(at, indent.c_str());
                data->CursorPos = data->SelectionStart = data->SelectionEnd = at + int(indent.size());
            }
        }
        if (!self->pending_insert.empty()) {
            const int at = data->CursorPos;
            data->InsertChars(at, self->pending_insert.c_str());
            data->CursorPos = data->SelectionStart = data->SelectionEnd = at + int(self->pending_insert.size());
            self->pending_insert.clear();
        }
        self->cursor = size_t(data->CursorPos);
        break;
    default:
        break;
    }
    return 0;
}

// It does not take the focus, because the next E would then go to the text and not close the window.
void FileEditor::jumpToCurrentFrame() {
    if (current.empty() || !isYaml() || !currentFrameOf)
        return;
    const int frame = currentFrameOf(current);
    if (frame < 0)
        return;
    for (const auto& o : deckOutline(buffer))
        if (o.frame == frame) {
            int line = 0;
            for (int i = 0; i < o.offset && i < int(buffer.size()); ++i)
                line += buffer[i] == '\n';
            scroll_line = line;
            return;
        }
}

void FileEditor::draw(WindowManager& wm) {
    if (!wm.isOpen(WindowType::FileEditor))
        return;

    // loaded on open so the lookup hitch never eats a keystroke
    if (!font_tried) {
        font_tried = true;
        try {
            mono = Code::LoadFont("Fira Code", kBasePx);
        } catch (const std::exception&) {
        } // the default face will do
    }

    // The set of files changes as slides come and go, and twice a second is often enough.
    {
        static auto stamp = Time::now();
        if (last_refresh < 0 || TimeFrom(stamp) > 0.5) {
            refreshFileList();
            stamp = Time::now();
            last_refresh = 0;
        }
    }

    // asked once, so a refusal to leave an unsaved file is not asked again every frame
    if (auto& req = requestedLine()) {
        // A file saved elsewhere, by an agent for instance, must not take the open one away.
        const bool saved_here = lastSave() && *lastSave() <= req->when &&
                                std::chrono::duration<double>(req->when - *lastSave()).count() < 5;
        if (!req->asked && (current == req->file || saved_here)) {
            req->asked = true;
            requestOpen(req->file);
        }
        if (current == req->file) {
            const int line = std::max(req->line - 1, 0);
            int off = 0;
            for (int l = 0; off < int(buffer.size()) && l < line; ++off)
                l += buffer[off] == '\n';
            scroll_line = line;
            if (focused_last_frame)
                jump_to = off;
            req.reset();
        }
    }

    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(900, 560), ImGuiCond_FirstUseEver);
    static const bool loaded = (theme::load(), true);
    (void)loaded;
    theme::push(kBgAlpha / 255.f);
    const bool visible = ImGui::Begin("Hot-reload files (E)", &open);
    if (!visible) {
        ImGui::End();
        theme::pop();
        if (!open) wm.CloseAll();
        return;
    }
    const bool win_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    focused_last_frame = win_focused;
    const bool has_tips = !current.empty() && WritingTips::available(current);
    const auto errors = ReloadErrors::all();

    // The left part has the file list, and the outline of the open deck below it.
    const auto outline = !current.empty() && isYaml() ? deckOutline(buffer) : std::vector<OutlineEntry>{};
    ImGui::BeginChild("left", ImVec2(260, 0));
    ImGui::BeginChild("list", ImVec2(0, outline.empty() ? 0 : ImGui::GetContentRegionAvail().y * 0.4f),
                      ImGuiChildFlags_Borders);
    if (files.empty())
        ImGui::TextDisabled("nothing watched yet");
    for (const auto& p : files) {
        bool sel = (p == current);
        const bool broken = errors.count(p) > 0;
        const bool absent = missing.count(p) > 0;
        if (broken || absent)
            ImGui::PushStyleColor(ImGuiCol_Text, broken ? theme::Red
                                                        : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Selectable(shortName(p).c_str(), sel))
            requestOpen(p);
        if (broken || absent)
            ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", p.string().c_str());
    }
    ImGui::EndChild();
    if (!outline.empty()) {
        ImGui::BeginChild("outline", ImVec2(0, 0), ImGuiChildFlags_Borders);
        ImGui::TextDisabled("outline");
        for (int i = 0; i < int(outline.size()); ++i) {
            const auto& o = outline[i];
            ImGui::PushID(i);
            if (o.frame >= 0)
                ImGui::Indent();
            if (ImGui::Selectable(o.text.c_str())) {
                jump_to = o.offset;
                if (o.frame >= 0 && onFrameJump)
                    onFrameJump(current, o.frame);
            }
            if (o.frame >= 0)
                ImGui::Unindent();
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // The right part has the editor.
    ImGui::BeginChild("edit", ImVec2(0, 0));
    const ImGuiID body_id = ImGui::GetID("##body");

    // the widget's own Escape reverts every edit, so it never sees one
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && pending == Pending::None) {
        if (ImGui::GetActiveID() == body_id)
            ImGui::ClearActiveID();
        else if (win_focused)
            open = false;
    }

    // Enter as pressed, Ctrl+Enter excepted since ImGui makes it leave the field
    enter_raw = ImGui::GetActiveID() == body_id && !ImGui::GetIO().KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
    enter_handled = false;

    // Ctrl+/, and the key that types '/' on an AZERTY layout, which ImGui sees as Period
    if (ImGui::GetActiveID() == body_id && ImGui::GetIO().KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_Slash, false) || ImGui::IsKeyPressed(ImGuiKey_Period, false)))
        comment_pending = true;

    // this ImGui build's AllowTabInput only implements plain Tab, so dedent is caught here
    if (ImGui::GetActiveID() == body_id && ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_Tab, false))
        shift_tab_pending = true;

    // N types a letter here, so Ctrl+N puts the free label in at the cursor
    if (ImGui::GetActiveID() == body_id && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N, false)) {
        const std::string l = LabelAnchor::suggestLabel();
        if (l.empty())
            spdlog::warn("[file-editor] could not find a free label to suggest");
        else
            pending_insert += l;
    }

    std::error_code exists_ec;
    if (current.empty()) {
        ImGui::TextDisabled("select a file");
    } else if (!dirty && !std::filesystem::exists(current, exists_ec)) {
        ImGui::TextUnformatted(current.filename().string().c_str());
        ImGui::TextDisabled("%s does not exist yet", current.string().c_str());
        if (ImGui::Button("Create file"))
            createFile();
        if (!save_error.empty())
            ImGui::TextColored(theme::Red, "%s", save_error.c_str());
    } else {
        // A clean buffer follows the disk. A buffer with edits is flagged instead.
        bool stale = changedOnDisk();
        if (stale && !dirty) {
            loadFromDisk();
            stale = false;
        }

        ImGui::TextUnformatted(current.filename().string().c_str());
        ImGui::SameLine();
        if (dirty && stale)
            ImGui::TextColored(theme::Red, "[modified, also changed on disk]");
        else if (dirty)
            ImGui::TextColored(theme::Orange, "[modified]");

        // only when focused, Ctrl+S on the slide saves labels and params
        const bool ctrl_s = win_focused && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false);
        if (ImGui::Button("Save") || (ctrl_s && dirty)) {
            if (stale)
                pending = Pending::Overwrite;
            else
                saveToDisk();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reload")) {
            if (dirty)
                pending = Pending::Reload;
            else
                loadFromDisk();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Reads the file again from the disk");
        if (load_failed) {
            ImGui::SameLine();
            ImGui::TextColored(theme::Red, "could not read file");
        }

        ImGui::SameLine();
        if (language.empty())
            ImGui::TextDisabled("no grammar");
        else
            ImGui::TextDisabled("%s", language.c_str());

        ImGui::SameLine();
        ImGui::SetNextItemWidth(80);
        // quarter steps, so only a handful of sizes get baked
        if (ImGui::SliderFloat("size", &text_scale, 0.75f, 3.0f, "%.2fx"))
            text_scale = std::round(text_scale * 4.f) / 4.f;

        if (has_tips) {
            ImGui::SameLine();
            ImGui::Checkbox("documentation", &show_tips);
        }

        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        int palette = theme::selected();
        if (ImGui::BeginCombo("##palette", theme::palettes()[palette].c_str())) {
            for (int i = 0; i < int(theme::palettes().size()); i++)
                if (ImGui::Selectable(theme::palettes()[i].c_str(), i == palette))
                    palette = i;
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Colors of the editor and of the documentation");
        if (palette != theme::selected())
            theme::select(palette);

        if (!save_error.empty())
            ImGui::TextColored(theme::Red, "%s", save_error.c_str());

        // what the last reload of this file said, at most 8 lines before it scrolls
        if (auto it = errors.find(current); it != errors.end()) {
            const int n = 1 + int(std::count(it->second.begin(), it->second.end(), '\n'));
            const float h = float(std::min(n, 8)) * ImGui::GetTextLineHeightWithSpacing() + 2.f * ImGui::GetStyle().WindowPadding.y;
            ImGui::BeginChild("errors", ImVec2(0, h), ImGuiChildFlags_Borders);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::Red);
            ImGui::TextUnformatted(it->second.c_str());
            ImGui::PopStyleColor();
            ImGui::EndChild();
        }

        ImGui::Separator();

        rehighlight();

        // an active field keeps its own copy of the text
        if (widget_reload) {
            widget_reload = false;
            if (ImGui::GetActiveID() == body_id)
                if (ImGuiInputTextState* st = ImGui::GetInputTextState(body_id))
                    st->ReloadUserBufAndKeepSelection();
        }

        ImGuiWindow* edit_win = ImGui::GetCurrentWindow();
        ImVec2 avail = ImGui::GetContentRegionAvail();
        // a null face keeps the current one, so the size still applies
        ImGui::PushFont(mono, kBasePx * text_scale);

        // a gutter for the line numbers, as wide as the largest one
        const int n_lines = 1 + int(std::count(buffer.begin(), buffer.end(), '\n'));
        const float digit_w = ImGui::CalcTextSize("0").x;
        const float gutter = (float(std::max<size_t>(std::to_string(n_lines).size(), 2)) + 1.5f) * digit_w;
        const float gutter_x = ImGui::GetCursorScreenPos().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + gutter);
        avail.x -= gutter;

        // the widget's own ink is transparent, every glyph is drawn below in the Dracula palette
        const ImU32 ink = ImU32(ImColor(editorStyle().text.getImColor()));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, seen(theme::Surface));
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, theme::Raised);
        ImGui::PushStyleColor(ImGuiCol_InputTextCursor, IM_COL32(0, 0, 0, 0));

        // the field takes the cursor from the callback, which only runs while it is active
        if ((jump_to >= 0 || pending_edit) && ImGui::GetActiveID() != body_id)
            ImGui::SetKeyboardFocusHere();
        if (ImGui::InputTextMultiline("##body", buffer.data(), buffer.size() + 1,
                                      avail,
                                      ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_CallbackAlways,
                                      inputCallback, this)) {
            dirty = true;
        }
        ImGui::PopStyleColor(4);

        {
            const ImVec2 p_min = ImGui::GetItemRectMin();
            const ImVec2 p_max = ImGui::GetItemRectMax();

            // vertical scroll lives on the multiline's own child window, focused or not
            char child_name[256];
            ImFormatString(child_name, sizeof(child_name), "%s/##body_%08X",
                           edit_win->Name, body_id);
            ImGuiWindow* body_win = ImGui::FindWindowByName(child_name);
            ImVec2 scroll = body_win ? body_win->Scroll : ImVec2(0.f, 0.f);
            // the state outlives the field's focus, and may describe another file
            const bool active = ImGui::GetActiveID() == body_id;
            ImGuiInputTextState* st = active ? ImGui::GetInputTextState(body_id) : nullptr;
            scroll.x = 0.f; // wrapped text never scrolls sideways

            const ImGuiStyle& gs = ImGui::GetStyle();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImFont* font = ImGui::GetFont();
            const float fs = ImGui::GetFontSize();
            const ImVec2 origin(p_min.x + gs.FramePadding.x - scroll.x,
                                p_min.y + gs.FramePadding.y - scroll.y);
            const char* base = buffer.c_str();
            auto measure = [&](size_t a, size_t b) {
                return font->CalcTextSizeA(fs, FLT_MAX, 0.f, base + a, base + b).x;
            };

            // ImGui's own wrap width, else clicks land rows away from the drawn text
            const float wrap_w = st && st->WrapWidth > 0.f ? st->WrapWidth
                                 : body_win             ? std::max(1.f, body_win->ContentRegionRect.GetWidth() - gs.FramePadding.x - (body_win->ScrollbarY ? 0.f : gs.ScrollbarSize))
                                                        : std::max(1.f, avail.x);

            // one row per wrapped piece of a line, trailing '\n' excluded
            struct Row {
                size_t b, e;
                int line;
            };
            std::vector<Row> rows;
            std::vector<int> line_row; // first row of each line
            for (size_t i = 0, b = 0; i <= buffer.size(); ++i) {
                if (i != buffer.size() && buffer[i] != '\n')
                    continue;
                line_row.push_back(int(rows.size()));
                const int li = int(line_row.size()) - 1;
                size_t r = b;
                do {
                    size_t re = i;
                    if (r < i) {
                        re = size_t(ImFontCalcWordWrapPositionEx(font, fs, base + r, base + i, wrap_w,
                                                                 ImDrawTextFlags_WrapKeepBlanks) -
                                    base);
                        if (re <= r) re = r + 1;
                    }
                    rows.push_back({r, re, li});
                    r = re;
                } while (r < i);
                b = i + 1;
            }

            if (scroll_line >= 0 && body_win) {
                const int li = std::min(scroll_line, int(line_row.size()) - 1);
                ImGui::SetScrollY(body_win, float(line_row[li]) * fs);
                scroll_line = -1;
            }

            const int n = int(rows.size());
            const int first = std::max(0, int(scroll.y / fs) - 1);
            const int lastl = std::min(n, first + int((p_max.y - p_min.y) / fs) + 3);

            int cpos = 0, cr = -1;
            if (st) {
                cpos = std::clamp(st->GetCursorPos(), 0, int(buffer.size()));
                cr = 0;
                while (cr + 1 < n && int(rows[cr + 1].b) <= cpos)
                    ++cr;
            }

            // right aligned, on the text's own line positions so they scroll with it
            const ImVec2 g_min(gutter_x, p_min.y), g_max(p_min.x, p_max.y);
            dl->AddRectFilled(g_min, g_max, seen(theme::Background));
            dl->PushClipRect(g_min, g_max, true);
            const ImU32 muted = ImGui::ColorConvertFloat4ToU32(theme::Comment);
            char num[16];
            for (int ri = first; ri < lastl; ++ri) {
                const int li = rows[ri].line;
                if (line_row[li] != ri)
                    continue;
                const int len = std::snprintf(num, sizeof(num), "%d", li + 1);
                const float w = font->CalcTextSizeA(fs, FLT_MAX, 0.f, num, num + len).x;
                dl->AddText(font, fs, ImVec2(p_min.x - 0.75f * digit_w - w, origin.y + float(ri) * fs),
                            cr >= 0 && li == rows[cr].line ? ink : muted, num, num + len);
            }
            dl->PopClipRect();

            // on the field's own child, which draws its selection over the parent
            ImDrawList* tl = body_win ? body_win->DrawList : dl;
            tl->PushClipRect(p_min, p_max, true);
            for (int ri = first; ri < lastl; ++ri) {
                const size_t b = rows[ri].b, e = rows[ri].e;
                const float y = origin.y + float(ri) * fs;
                float x = origin.x;
                size_t seg = b;
                // first run that reaches into this line
                size_t k = 0;
                while (k < runs.size() && runs[k].end <= seg)
                    ++k;
                while (seg < e) {
                    while (k < runs.size() && runs[k].end <= seg)
                        ++k;
                    ImU32 col;
                    size_t seg_end;
                    if (k < runs.size() && runs[k].begin <= seg) {
                        col = runs[k].color;
                        seg_end = std::min(e, runs[k].end);
                    } else {
                        col = ink;
                        seg_end = (k < runs.size()) ? std::min(e, runs[k].begin) : e;
                    }
                    if (seg_end <= seg) break;
                    tl->AddText(font, fs, ImVec2(x, y), col, base + seg, base + seg_end);
                    x += measure(seg, seg_end);
                    seg = seg_end;
                }
            }

            // our own caret, the widget's is transparent too
            if (st) {
                const float cx = origin.x + measure(rows[cr].b, std::min(size_t(cpos), rows[cr].e));
                const float cy = origin.y + float(cr) * fs;
                if (std::fmod(st->CursorAnim, 1.2f) <= 0.8f)
                    tl->AddLine(ImVec2(cx, cy + 1.f), ImVec2(cx, cy + fs - 1.f), ink, 1.f);
            }
            tl->PopClipRect();
        }

        ImGui::PopFont();
    }

    ImGui::EndChild();

    // the fullscreen slide window hands every uncaptured click to polyscope's camera
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem | ImGuiHoveredFlags_AllowWhenBlockedByPopup) || pending != Pending::None || (win_focused && ImGui::IsAnyItemActive()))
        ImGui::SetNextFrameWantCaptureMouse(true);

    drawPendingPopup();
    const ImVec2 win_pos = ImGui::GetWindowPos();
    const ImVec2 win_size = ImGui::GetWindowSize();
    ImGui::End();
    theme::pop();

    // its own window on the editor's right edge, so the editor keeps its width
    if (has_tips && show_tips) {
        ImGui::SetNextWindowPos(ImVec2(win_pos.x + win_size.x, win_pos.y));
        ImGui::SetNextWindowSize(ImVec2(kTipsWidth, win_size.y));
        theme::push(kBgAlpha / 255.f);
        if (ImGui::Begin("Documentation##file-editor", nullptr,
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing))
            if (auto e = WritingTips::draw(current, buffer, cursor, mono, kBasePx))
                pending_edit = e;
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) || (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsAnyItemActive()))
            ImGui::SetNextFrameWantCaptureMouse(true);
        ImGui::End();
        theme::pop();
    }

    // Closing keeps the buffer with its edits. Quitting asks about them.
    if (!open)
        wm.CloseAll();
}

} // namespace slope
