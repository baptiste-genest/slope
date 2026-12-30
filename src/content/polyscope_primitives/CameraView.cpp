#include "content/polyscope_primitives/CameraView.h"
#include "extern/json.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stdexcept>

slope::CameraViewPtr slope::CameraView::Add(const vec& f, const vec& t, const vec& up, bool flyTo) {
    return std::make_shared<CameraView>(toVec3(f), toVec3(t), toVec3(up), flyTo);
}

slope::CameraViewPtr slope::CameraView::Add(std::string file, bool flyTo) {
    auto cam = std::make_shared<CameraView>("", flyTo);
    cam->file = formatCameraFilename(file);
    cam->read();
    return cam;
}

void slope::CameraView::read() {
    std::ifstream camfile(file);
    if (!camfile.is_open())
        throw std::runtime_error("no camera view at \"" + file + "\"");
    std::string str((std::istreambuf_iterator<char>(camfile)),
                    std::istreambuf_iterator<char>());
    jsonContent = removeResolutionFromCamfile(str);
    fromFile = true;
    try {
        auto j = nlohmann::json::parse(jsonContent);
        if (j.contains("fov"))
            setSavedFov(j["fov"].get<float>());
    } catch (const std::exception&) {
    }
}

slope::CameraViewPtr slope::CameraView::Frame(const std::string& name, const Framing& look, bool flyTo) {
    auto cam = std::make_shared<CameraView>();
    cam->flyTo = flyTo;
    cam->file = formatCameraFilename(name);
    cam->framing = look;
    return cam;
}

void slope::CameraView::frame() {
    if (std::error_code ec; std::filesystem::exists(file, ec))
        return read();
    fromFile = false;
    saved_fov = polyscope::view::defaultFov;
    up = glm::vec3(0, 0, 1);
    framing(from, to);
}

void slope::CameraView::fit(const glm::vec3& lo, const glm::vec3& hi, float fov, float aspect, glm::vec3& from, glm::vec3& to) {
    to = 0.5f * (lo + hi);
    // same direction as the view at the start of a show
    const glm::vec3 away_dir = glm::normalize(glm::vec3(1.5f, 0, 0.1f));
    const glm::mat3 turn(glm::lookAt(away_dir, glm::vec3(0), glm::vec3(0, 0, 1)));
    const float y = std::tan(glm::radians(fov) * 0.5f), x = y * aspect;
    // the distance at which every corner is inside
    float away = 0;
    for (int i = 0; i < 8; i++) {
        const glm::vec3 c = turn * (glm::vec3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z) - to);
        away = std::max({away, c.z + std::abs(c.x) / x, c.z + std::abs(c.y) / y});
    }
    const float margin = 1.15f;
    from = to + std::max(margin * away, 1e-3f) * away_dir;
}

bool slope::CameraView::save(const std::string& path) {
    std::ofstream out(path);
    out << removeResolutionFromCamfile(polyscope::view::getCameraJson());
    out.close();
    if (!out)
        return false;
    if (path != file)
        return true;
    read();
    current->landing = polyscope::view::getCameraViewMatrix();
    return true;
}

bool slope::CameraView::sameAs(const CameraView& o) const {
    if (file != o.file || bool(framing) != bool(o.framing) || point_name != o.point_name)
        return false;
    if (framing) {
        // this view may not be enabled yet, and only then it reads its file
        std::ifstream saved(file);
        if (saved.is_open() != o.fromFile)
            return false;
        const std::string content((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
        return !o.fromFile || removeResolutionFromCamfile(content) == o.jsonContent;
    }
    if (fromFile != o.fromFile)
        return false;
    return fromFile ? jsonContent == o.jsonContent : from == o.from && to == o.to && up == o.up;
}

void slope::CameraView::Show(const CameraViewPtr& view, bool fly, bool keep_turned) {
    const bool stays = keep_turned && view->isTurned();
    current->view = view;
    if (!stays)
        view->enable(fly);
}

bool slope::CameraView::isTurned() const {
    if (polyscope::view::midflight || !current->view || !sameAs(*current->view))
        return false;
    for (int c = 0; c < 4; c++)
        if (glm::length(polyscope::view::viewMat[c] - current->landing[c]) > 1e-4f)
            return true;
    return false;
}

void slope::CameraView::setFollow(const std::string& name, const std::function<std::optional<vec>()>& p) {
    point_name = name;
    point = p;
}

// Rotation of the camera at the end of a flight. The mat3x4 of glm is transposed, so polyscope stores the inverse.
static glm::mat3 flightRotation() {
    return glm::transpose(glm::mat3_cast(polyscope::view::flightTargetViewR.real));
}

void slope::CameraView::followPoint(glm::mat4* other) {
    namespace view = polyscope::view;
    if (!current->point)
        return;
    const auto p = current->point();
    if (!p || !p->allFinite())
        return;
    // the view center is the position of the point in the last frame
    const glm::vec3 before = view::viewCenter, now = toVec3(*p);
    auto center = [&](glm::mat4& m) {
        const float away = std::max(-(m * glm::vec4(before, 1)).z, 1e-3f);
        m[3] = glm::vec4(glm::vec3(0, 0, -away) - glm::mat3(m) * now, 1);
    };
    if (view::midflight) {
        // move the end of the flight to the current position of the point
        const glm::vec3 ahead = -flightRotation()[2];
        view::flightTargetViewT = now - std::max(glm::dot(before - view::flightTargetViewT, ahead), 1e-3f) * ahead;
    } else if (current->replayed)
        center(current->replayed->target);
    else
        center(view::viewMat);
    center(current->landing);
    if (other)
        center(*other);
    view::viewCenter = now;
}

void slope::CameraView::replayFlight(float seconds) {
    if (!current->replayed)
        return;
    const CameraState::Flight& f = *current->replayed;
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
    current->replayed.reset();
}

glm::mat4 slope::CameraView::destination() {
    namespace view = polyscope::view;
    if (const auto& replayed = current->replayed) {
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
    const glm::mat4 pose = glm::translate(glm::mat4(1), view::flightTargetViewT) * glm::mat4(flightRotation());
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
