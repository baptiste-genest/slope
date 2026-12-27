#include "slides/capture/CameraExporter.h"
#include "content/polyscope_primitives/CameraView.h"
#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <spdlog/spdlog.h>

// Name that gives this file in formatCameraFilename.
static std::string viewName(const std::string& file) {
    const std::string& folder = slope::Options::ProjectViewsPath;
    if (!file.starts_with(folder) || !file.ends_with(".json"))
        return file;
    return file.substr(folder.size(), file.size() - folder.size() - 5);
}

void slope::CameraExporter::open(const ViewportPtr& v, const CameraViewPtr& current) {
    viewport = v;
    view = current;
    focused = false;
    std::string name = view ? viewName(view->getFile()) : "";
    // a viewport finds the file with its own name
    if (name.empty() && viewport)
        name = viewport->getName();
    std::snprintf(filename_buf, sizeof(filename_buf), "%s", name.c_str());
}

std::string slope::CameraExporter::typedName() const {
    std::string name = filename_buf;
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    if (name.ends_with(".json") && !name.starts_with('/'))
        name.resize(name.size() - 5);
    return name;
}

std::string slope::CameraExporter::save(const std::string& name) const {
    const std::string file = formatCameraFilename(name);
    std::optional<Viewport::Scope> in;
    if (viewport)
        in.emplace(*viewport);
    if (!(view ? *view : CameraView()).save(file)) {
        spdlog::error("cannot write the camera view {}", file);
        return "cannot write " + file;
    }
    spdlog::info("camera view saved at {}", file);
    if (view && view->getFile() == file)
        return "camera saved in " + file;
    // nothing reads a new file yet
    return "camera saved, use it with \"camera: " + name + "\"" + (viewport ? " and \"in: " + viewport->getName() + "\"" : "");
}

std::string slope::CameraExporter::drawPopup(WindowManager& wm) {
    const char* title = "Save the camera";
    if (!ImGui::IsPopupOpen(title))
        ImGui::OpenPopup(title);
    ImGui::SetNextWindowSizeConstraints(ImVec2(300, 0), ImVec2(FLT_MAX, FLT_MAX));
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return "";

    if (viewport)
        ImGui::Text("Camera of the viewport %s", viewport->getName().c_str());
    else
        ImGui::Text("Camera of the scene");

    ImGui::SetNextItemWidth(ImGui::GetIO().DisplaySize.x * 0.25f);
    // the key that opened the pop-up must not write its letter
    if (!focused && !ImGui::IsKeyDown(ImGuiKey_C)) {
        ImGui::SetKeyboardFocusHere();
        focused = true;
    }
    bool wanted = ImGui::InputTextWithHint("##name", "name of the view", filename_buf, sizeof(filename_buf),
                                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const std::string name = typedName();
    const std::string file = name.empty() ? "" : formatCameraFilename(name);

    std::error_code ec;
    if (name.empty())
        ImGui::TextDisabled("Write a name");
    else if (std::filesystem::exists(file, ec))
        ImGui::Text("Replaces %s", file.c_str());
    else
        ImGui::TextDisabled("New file %s", file.c_str());
    if (const auto others = name.empty() ? "" : Viewport::Using(file, viewport); !others.empty())
        ImGui::Text("This also changes %s", others.c_str());

    ImGui::BeginDisabled(name.empty());
    wanted |= ImGui::Button("Save (Enter)");
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancelled = ImGui::Button("Cancel (Escape)") || ImGui::IsKeyPressed(ImGuiKey_Escape, false);

    std::string message;
    if (!cancelled && wanted && !name.empty())
        message = save(name);
    else if (wanted)
        focused = false; // Enter without a name leaves the field
    if (cancelled || !message.empty()) {
        wm.CloseAll();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return message;
}
