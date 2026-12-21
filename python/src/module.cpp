#include <csignal>
#include <filesystem>
#include <map>
#include <optional>

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <spdlog/spdlog.h>

#include "slope.h"

namespace nb = nanobind;
using namespace nb::literals;
using namespace slope;

// polyscope_bindings/core.cpp, generated from the polyscope package
void slope_bind_polyscope(nb::module_& m);

namespace {

using Points = nb::ndarray<const double, nb::shape<-1, 3>, nb::c_contig, nb::device::cpu>;
using Indices = nb::ndarray<const int64_t, nb::ndim<2>, nb::c_contig, nb::device::cpu>;

vecs toVecs(const Points& X) {
    vecs V(X.shape(0));
    for (size_t i = 0; i < V.size(); i++)
        V[i] = vec(X(i, 0), X(i, 1), X(i, 2));
    return V;
}

Faces toFaces(const Indices& F) {
    Faces faces(F.shape(0), Face(F.shape(1)));
    for (size_t i = 0; i < faces.size(); i++)
        for (size_t j = 0; j < faces[i].size(); j++)
            faces[i][j] = size_t(F(i, j));
    return faces;
}

nb::ndarray<nb::numpy, double, nb::shape<-1, 3>> toArray(const vecs& V) {
    auto* data = new double[V.size() * 3];
    for (size_t i = 0; i < V.size(); i++)
        for (int k = 0; k < 3; k++)
            data[3 * i + k] = V[i](k);
    nb::capsule owner(data, [](void* p) noexcept { delete[] static_cast<double*>(p); });
    return {data, {V.size(), 3}, owner};
}

nb::ndarray<nb::numpy, int64_t, nb::ndim<2>> toArray(const Faces& F) {
    size_t k = F.empty() ? 3 : F[0].size();
    for (const auto& f : F)
        if (f.size() != k)
            throw std::invalid_argument("getFaces needs faces of a single size");
    auto* data = new int64_t[F.size() * k];
    for (size_t i = 0; i < F.size(); i++)
        for (size_t j = 0; j < k; j++)
            data[k * i + j] = int64_t(F[i][j]);
    nb::capsule owner(data, [](void* p) noexcept { delete[] static_cast<int64_t*>(p); });
    return {data, {F.size(), k}, owner};
}

// A Python function held by slope. All are dropped while Python still runs.
struct PyCallable {
    nb::object fn;
    PrimitiveID owner;
};
std::vector<std::weak_ptr<PyCallable>> live_callables;
std::map<PrimitiveID, std::weak_ptr<PyCallable>> python_updaters;
std::map<PrimitiveID, std::string> object_names;

void releaseCallables() {
    for (auto& w : live_callables)
        if (auto c = w.lock())
            c->fn.reset();
    live_callables.clear();
    python_updaters.clear();
}

std::string ownerName(PrimitiveID pid) {
    auto it = object_names.find(pid);
    return it != object_names.end() ? "\"" + it->second + "\"" : "primitive " + std::to_string(pid);
}

Updater wrapUpdater(nb::callable f, PrimitiveID owner) {
    auto c = std::make_shared<PyCallable>(PyCallable{std::move(f), owner});
    live_callables.push_back(c);
    python_updaters[owner] = c;
    return [c](TimeObject t) {
        nb::gil_scoped_acquire gil;
        if (!c->fn.is_valid())
            return;
        try {
            c->fn(t);
        } catch (const std::exception& e) {
            spdlog::error("[python] the updater of {} failed and stays off until restart\n{}", ownerName(c->owner), e.what());
            c->fn.reset();
        }
    };
}

const std::type_info& defaultUpdaterType() {
    static const std::type_info& t = Mesh().updater.target_type();
    return t;
}

// kept alive for the whole run, slope may hold on to argv
std::vector<std::string> argv_storage;
std::vector<char*> argv_pointers;

} // namespace

NB_MODULE(_slope, m) {
    m.doc() = "3D slides on top of your scientific code";

    auto psb = m.def_submodule("polyscope_bindings", "polyscope bindings sharing slope's polyscope");
    slope_bind_polyscope(psb);
    nb::module_::import_("sys").attr("modules")["polyscope_bindings"] = psb;

    nb::module_::import_("atexit").attr("register")(nb::cpp_function([] { releaseCallables(); }));

    nb::class_<TimeObject>(m, "TimeObject")
        .def_ro("from_begin", &TimeObject::from_begin)
        .def_ro("from_action", &TimeObject::from_action)
        .def_ro("inner_time", &TimeObject::inner_time)
        .def_ro("delta_time", &TimeObject::delta_time)
        .def_ro("absolute_frame_number", &TimeObject::absolute_frame_number)
        .def_ro("relative_frame_number", &TimeObject::relative_frame_number)
        .def_ro("transition_parameter", &TimeObject::transition_parameter)
        .def_ro("slide_progress", &TimeObject::slide_progress)
        .def("afterKeyframe", &TimeObject::afterKeyframe, "name"_a)
        .def("beforeKeyframe", &TimeObject::beforeKeyframe, "name"_a)
        .def("atKeyframe", &TimeObject::atKeyframe, "name"_a)
        .def("slidesSinceKeyframe", &TimeObject::slidesSinceKeyframe, "name"_a)
        .def("secondsSinceKeyframe", &TimeObject::secondsSinceKeyframe, "name"_a)
        .def("slidePosition", &TimeObject::slidePosition)
        .def("duringKeyframe",
             nb::overload_cast<const std::string&, bool>(&TimeObject::duringKeyframe, nb::const_),
             "name"_a, "sequential"_a = false)
        .def("duringKeyframe",
             nb::overload_cast<const std::string&, const std::string&, bool>(&TimeObject::duringKeyframe, nb::const_),
             "from_"_a, "to"_a, "sequential"_a = false)
        .def("sinceKeyframe", &TimeObject::sinceKeyframe, "name"_a, "sequential"_a = false);

    nb::class_<Primitive>(m, "Primitive")
        .def_ro("pid", &Primitive::pid)
        .def_prop_rw(
            "updater",
            [](Primitive& p) -> nb::object {
                auto it = python_updaters.find(p.pid);
                if (it != python_updaters.end())
                    if (auto c = it->second.lock(); c && c->fn.is_valid())
                        return c->fn;
                return nb::none();
            },
            [](Primitive& p, nb::callable f) {
                if (p.updater && p.updater.target_type() != defaultUpdaterType())
                    if (PyErr_WarnEx(PyExc_UserWarning, ("the new updater of " + ownerName(p.pid) + " replaces the one it had").c_str(), 1) < 0)
                        throw nb::python_error();
                p.updater = wrapUpdater(std::move(f), p.pid);
            });

    nb::class_<PolyscopePrimitive, Primitive>(m, "PolyscopePrimitive");

    nb::class_<Mesh, PolyscopePrimitive>(m, "Mesh")
        .def_static("Add", [](const Points& V, const Indices& F, bool smooth) { return Mesh::Add(toVecs(V), toFaces(F), smooth); },
                    "V"_a, "F"_a, "smooth"_a = true)
        .def_static("Add", nb::overload_cast<const std::string&, bool>(&Mesh::Add), "objfile"_a, "smooth"_a = true)
        .def("updateMesh", [](Mesh& mesh, const Points& X) {
            if (X.shape(0) != mesh.vertexCount())
                throw std::invalid_argument("updateMesh needs " + std::to_string(mesh.vertexCount()) + " vertices, got " + std::to_string(X.shape(0)));
            mesh.updateMesh(toVecs(X));
        }, "X"_a)
        .def("getVertices", [](const Mesh& mesh) { return toArray(mesh.getVertices()); })
        .def("getFaces", [](const Mesh& mesh) { return toArray(mesh.getFaces()); })
        .def("vertexCount", &Mesh::vertexCount)
        .def("setSmooth", &Mesh::setSmooth, "set"_a)
        .def("normalize", &Mesh::normalize)
        .def_prop_ro("pc", [](Mesh& mesh) { return mesh.pc; }, nb::rv_policy::reference_internal);

    nb::class_<DeckLoader>(m, "DeckLoader")
        .def(nb::init<>())
        .def("init", [](DeckLoader& deck, const std::string& project_name, const std::string& deck_file,
                        std::optional<std::vector<std::string>> argv) {
            if (!argv)
                argv = nb::cast<std::vector<std::string>>(nb::module_::import_("sys").attr("argv"));
            argv_storage = *argv;
            if (argv_storage.empty())
                argv_storage.push_back("python");
            // a script's folder is its project, unless told otherwise
            if (std::find(argv_storage.begin(), argv_storage.end(), "--project_path") == argv_storage.end()) {
                auto script = std::filesystem::absolute(argv_storage[0]);
                argv_storage.push_back("--project_path");
                argv_storage.push_back(script.parent_path().string());
            }
            argv_pointers.clear();
            for (auto& a : argv_storage)
                argv_pointers.push_back(a.data());
            argv_pointers.push_back(nullptr);
            deck.init(project_name, deck_file, int(argv_storage.size()), argv_pointers.data());
        }, "project_name"_a, "deck_file"_a, "argv"_a = nb::none())
        .def("registerObject", [](DeckLoader& deck, const std::string& name, PrimitivePtr ptr) {
            object_names[ptr->pid] = name;
            deck.registerObject(name, ptr);
        }, "name"_a, "primitive"_a)
        .def("run", [](DeckLoader& deck) {
            // Python cannot see Ctrl+C while the loop holds the thread, so it quits like a C++ deck
            auto previous = std::signal(SIGINT, SIG_DFL);
            {
                nb::gil_scoped_release release;
                deck.run();
            }
            std::signal(SIGINT, previous);
            releaseCallables();
        });
}
