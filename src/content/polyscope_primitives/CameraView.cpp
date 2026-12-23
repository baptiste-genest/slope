#include "content/polyscope_primitives/CameraView.h"
#include "extern/json.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stdexcept>

slope::CameraViewPtr slope::CameraView::Add(const vec& f, const vec& t, const vec& up, bool flyTo) {
    return std::make_shared<CameraView>(toVec3(f), toVec3(t), toVec3(up), flyTo);
}

slope::CameraViewPtr slope::CameraView::Add(std::string file, bool flyTo) {
    file = formatCameraFilename(file);
    std::ifstream camfile(file);
    if (!camfile.is_open())
        throw std::runtime_error("no camera view at \"" + file + "\"");
    std::string str((std::istreambuf_iterator<char>(camfile)),
                    std::istreambuf_iterator<char>());
    str = removeResolutionFromCamfile(str);

    auto cam = std::make_shared<CameraView>(str, flyTo);
    try {
        auto j = nlohmann::json::parse(str);
        if (j.contains("fov"))
            cam->setSavedFov(j["fov"].get<float>());
    } catch (const std::exception&) {
    }
    return cam;
}

void slope::CameraView::replayFlight(float seconds) {
    if (!replayed)
        return;
    const Flight& f = *replayed;
    // same path as a polyscope flight
    const float t = f.seconds > 0 ? glm::clamp(seconds / f.seconds, 0.f, 1.f) : 1.f, smooth = glm::smoothstep(0.f, 1.f, t);
    const glm::mat4 a = glm::inverse(f.start), b = glm::inverse(f.target);
    const glm::quat turn = glm::slerp(glm::quat_cast(glm::mat3(a)), glm::quat_cast(glm::mat3(b)), smooth);
    const glm::vec3 eye = glm::mix(glm::vec3(a[3]), glm::vec3(b[3]), smooth);
    polyscope::view::setCameraViewMatrix(t < 1 ? glm::inverse(glm::translate(glm::mat4(1), eye) * glm::mat4_cast(turn)) : f.target);
    polyscope::view::fov = glm::mix(f.start_fov, f.target_fov, t);
}

void slope::CameraView::endReplay() {
    replayFlight(1e6f);
    replayed.reset();
}

glm::mat4 slope::CameraView::destination() {
    namespace view = polyscope::view;
    if (replayed) {
        const float fov = view::fov;
        view::fov = replayed->target_fov;
        const glm::mat4 projection = view::getCameraPerspectiveMatrix();
        view::fov = fov;
        return projection * replayed->target;
    }
    if (!view::midflight)
        return view::getCameraPerspectiveMatrix() * view::getCameraViewMatrix();
    const float fov = view::fov;
    view::fov = view::flightTargetFov;
    const glm::mat4 projection = view::getCameraPerspectiveMatrix();
    view::fov = fov;
    const glm::mat4 pose = glm::translate(glm::mat4(1), view::flightTargetViewT) * glm::mat4_cast(view::flightTargetViewR.real);
    return projection * glm::inverse(pose);
}

slope::vec slope::CameraView::toVec(polyscope::view::UpDir d) {
    using Up = polyscope::view::UpDir;
    switch (d) {
    case Up::XUp: return vec(1, 0, 0);
    case Up::NegXUp: return vec(-1, 0, 0);
    case Up::YUp: return vec(0, 1, 0);
    case Up::NegYUp: return vec(0, -1, 0);
    case Up::NegZUp: return vec(0, 0, -1);
    default: return vec(0, 0, 1);
    }
}

slope::vec slope::CameraView::upAxisOf(const glm::mat4& view) {
    const glm::vec3 right(view[0][0], view[1][0], view[2][0]), up(view[0][1], view[1][1], view[2][1]);
    // the up axis is orthogonal to the right of the camera, because orbiting keeps the horizon level
    int best = -1;
    for (int i = 0; i < 3; i++)
        if (std::abs(right[i]) < 1e-3f && std::abs(up[i]) > 0.05f && (best < 0 || std::abs(up[i]) > std::abs(up[best])))
            best = i;
    if (best < 0)
        return toVec(closestAxis(up));
    vec axis = vec::Zero();
    axis[best] = up[best] < 0 ? -1 : 1;
    return axis;
}

std::string slope::formatCameraFilename(std::string file) {
    if (file[0] != '/') {
        file = Options::ProjectViewsPath + file + ".json";
    }
    return file;
}

std::string slope::removeResolutionFromCamfile(std::string str) {
    using json = nlohmann::json;
    json j = json::parse(str);
    {
        auto it = j.find("windowHeight");
        if (it != j.end())
            j.erase(it);
    }
    {
        auto it = j.find("windowWidth");
        if (it != j.end())
            j.erase(it);
    }
    return j.dump();
}
