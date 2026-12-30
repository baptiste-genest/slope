#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <optional>
#include <variant>

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/array.h>
#include <nanobind/stl/filesystem.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/variant.h>
#include <nanobind/stl/vector.h>

#include <spdlog/spdlog.h>

#include "slope.h"
#include "content/config/ReloadErrors.h"
#include "slides/ui/FileEditor.h"
#include "slides/ui/NewProject.h"

#include <polyscope/curve_network.h>
#include <polyscope/point_cloud.h>
#include <polyscope/surface_mesh.h>
#include <polyscope/volume_grid.h>
#include <polyscope/volume_mesh.h>

namespace nb = nanobind;
using namespace nb::literals;
using namespace slope;

// Geometry given as a numpy array or as nested lists.
struct PointsArg { vecs v; };
struct FacesArg { Faces f; };
struct EdgesArg { Curve3D::edges e; };

// polyscope_bindings/core.cpp, generated from the polyscope package
void slope_bind_polyscope(nb::module_& m);

namespace {

using Points = nb::ndarray<const double, nb::shape<-1, 3>, nb::c_contig, nb::device::cpu>;
using V3 = std::array<double, 3>;
using V2 = std::array<double, 2>;
using V4 = std::array<double, 4>;

RGBA toRGBA(const V4& x) { return RGBA(float(x[0]), float(x[1]), float(x[2]), float(x[3])); }
std::array<float, 4> fromRGBA(const RGBA& c) { return {c.Value.x, c.Value.y, c.Value.z, c.Value.w}; }

vec toVec(const V3& x) { return vec(x[0], x[1], x[2]); }

vecs toVecs(const Points& X) {
    vecs V(X.shape(0));
    for (size_t i = 0; i < V.size(); i++)
        V[i] = vec(X(i, 0), X(i, 1), X(i, 2));
    return V;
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

template <class V>
nb::ndarray<nb::numpy, double, nb::ndim<1>> toArray1(const V& x) {
    auto* data = new double[x.size()];
    for (int k = 0; k < int(x.size()); k++)
        data[k] = x(k);
    nb::capsule owner(data, [](void* p) noexcept { delete[] static_cast<double*>(p); });
    return {data, {size_t(x.size())}, owner};
}

} // namespace

namespace nanobind::detail {

// tries the numpy array first, then a sequence of sequences
template <class Arg, class Array, class Rows, class Fill>
bool castGeometry(handle src, uint8_t flags, cleanup_list* cl, Arg& out, Fill fill) noexcept {
    make_caster<Array> a;
    if (a.from_python(src, flags, cl)) {
        fill(out, a.value);
        return true;
    }
    if (!PySequence_Check(src.ptr()) || PyUnicode_Check(src.ptr()))
        return false;
    Rows rows;
    if (!nb::try_cast(src, rows))
        return false;
    fill(out, rows);
    return true;
}

template <> struct type_caster<PointsArg> {
    NB_TYPE_CASTER(PointsArg, const_name("numpy.typing.ArrayLike"))
    bool from_python(handle src, uint8_t flags, cleanup_list* cl) noexcept {
        using Arr = nb::ndarray<const double, nb::shape<-1, 3>, nb::c_contig, nb::device::cpu>;
        return castGeometry<PointsArg, Arr, std::vector<std::array<double, 3>>>(src, flags, cl, value, [](PointsArg& o, const auto& X) {
            if constexpr (std::is_same_v<std::decay_t<decltype(X)>, Arr>) {
                o.v.resize(X.shape(0));
                for (size_t i = 0; i < o.v.size(); i++)
                    o.v[i] = slope::vec(X(i, 0), X(i, 1), X(i, 2));
            } else {
                o.v.resize(X.size());
                for (size_t i = 0; i < o.v.size(); i++)
                    o.v[i] = slope::vec(X[i][0], X[i][1], X[i][2]);
            }
        });
    }
};

template <> struct type_caster<FacesArg> {
    NB_TYPE_CASTER(FacesArg, const_name("numpy.typing.ArrayLike"))
    bool from_python(handle src, uint8_t flags, cleanup_list* cl) noexcept {
        using Arr = nb::ndarray<const int64_t, nb::ndim<2>, nb::c_contig, nb::device::cpu>;
        return castGeometry<FacesArg, Arr, std::vector<std::vector<int64_t>>>(src, flags, cl, value, [](FacesArg& o, const auto& F) {
            if constexpr (std::is_same_v<std::decay_t<decltype(F)>, Arr>) {
                o.f.assign(F.shape(0), slope::Face(F.shape(1)));
                for (size_t i = 0; i < o.f.size(); i++)
                    for (size_t j = 0; j < o.f[i].size(); j++)
                        o.f[i][j] = size_t(F(i, j));
            } else {
                o.f.resize(F.size());
                for (size_t i = 0; i < F.size(); i++)
                    o.f[i].assign(F[i].begin(), F[i].end());
            }
        });
    }
};

template <> struct type_caster<EdgesArg> {
    NB_TYPE_CASTER(EdgesArg, const_name("numpy.typing.ArrayLike"))
    bool from_python(handle src, uint8_t flags, cleanup_list* cl) noexcept {
        using Arr = nb::ndarray<const int64_t, nb::shape<-1, 2>, nb::c_contig, nb::device::cpu>;
        return castGeometry<EdgesArg, Arr, std::vector<std::array<int64_t, 2>>>(src, flags, cl, value, [](EdgesArg& o, const auto& E) {
            if constexpr (std::is_same_v<std::decay_t<decltype(E)>, Arr>) {
                o.e.resize(E.shape(0));
                for (size_t i = 0; i < o.e.size(); i++)
                    o.e[i] = {int(E(i, 0)), int(E(i, 1))};
            } else {
                o.e.resize(E.size());
                for (size_t i = 0; i < E.size(); i++)
                    o.e[i] = {int(E[i][0]), int(E[i][1])};
            }
        });
    }
};

} // namespace nanobind::detail

namespace {

// A Python function held by slope. All are dropped while Python still runs.
struct PyCallable {
    nb::object fn;
    PrimitiveID owner = -1;
    std::string label;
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

std::shared_ptr<PyCallable> keep(nb::callable f, std::string label = "") {
    auto c = std::make_shared<PyCallable>(PyCallable{std::move(f), -1, std::move(label)});
    live_callables.push_back(c);
    return c;
}

// Opens the editor at the line of a failed callback.
void showCallbackError(const std::exception& e);
// Says when a failed callback runs again.
const char* untilWhen();

Updater wrapUpdater(nb::callable f, PrimitiveID owner) {
    auto c = keep(std::move(f));
    c->owner = owner;
    python_updaters[owner] = c;
    return [c](TimeObject t) {
        nb::gil_scoped_acquire gil;
        if (!c->fn.is_valid())
            return;
        try {
            c->fn(t);
        } catch (const std::exception& e) {
            spdlog::error("[python] the updater of {} failed and stays off until {}\n{}", ownerName(c->owner), untilWhen(), e.what());
            showCallbackError(e);
            c->fn.reset();
        }
    };
}

template <class R>
R fromPython(nb::handle h);
template <>
vec fromPython<vec>(nb::handle h) { return toVec(nb::cast<V3>(h)); }
template <>
vec2 fromPython<vec2>(nb::handle h) {
    auto x = nb::cast<V2>(h);
    return vec2(x[0], x[1]);
}

// When the Python function raises, the error is logged once and the last value stays.
template <class R, class... A>
std::function<R(A...)> wrapFunction(std::shared_ptr<PyCallable> c, R initial) {
    auto last = std::make_shared<R>(initial);
    return [c, last](A... a) -> R {
        nb::gil_scoped_acquire gil;
        if (!c->fn.is_valid())
            return *last;
        try {
            *last = fromPython<R>(c->fn(a...));
        } catch (const std::exception& e) {
            const std::string who = c->label.empty() ? "the function of " + ownerName(c->owner) : c->label;
            spdlog::error("[python] {} failed and keeps its last value until {}\n{}", who, untilWhen(), e.what());
            showCallbackError(e);
            c->fn.reset();
        }
        return *last;
    };
}

// A number or 1 to 4 numbers, as uniforms and snippet values hold them.
struct Components {
    std::array<scalar, 4> v{{0, 0, 0, 0}};
    int n = 0;
};
template <>
Components fromPython<Components>(nb::handle h) {
    Components c;
    if (!PySequence_Check(h.ptr())) {
        c.v[0] = nb::cast<double>(h);
        c.n = 1;
        return c;
    }
    auto x = nb::cast<std::vector<double>>(h);
    if (x.empty() || x.size() > 4)
        throw nb::value_error("expected a number or 1 to 4 numbers");
    std::copy(x.begin(), x.end(), c.v.begin());
    c.n = int(x.size());
    return c;
}

nb::object toPython(const scalar* v, int n) {
    if (n == 1)
        return nb::float_(v[0]);
    nb::list l;
    for (int i = 0; i < n; i++)
        l.append(v[i]);
    return nb::tuple(l);
}

// the number of required positional parameters, which picks the C++ overload as for a lambda
size_t arity(nb::handle f) {
    try {
        nb::object inspect = nb::module_::import_("inspect");
        nb::object empty = inspect.attr("Parameter").attr("empty");
        size_t n = 0;
        for (nb::handle p : inspect.attr("signature")(f).attr("parameters").attr("values")()) {
            const int kind = nb::cast<int>(p.attr("kind"));
            if (kind == 2) // *args, which takes the time too
                return 2;
            if (kind <= 1 && p.attr("default").is(empty))
                n++;
        }
        return n;
    } catch (const nb::python_error&) {
        return 1;
    }
}

// The registry's own pointer. One made by nanobind holds the Python object, which slope would keep forever.
template <class T>
std::shared_ptr<T> owned(const std::shared_ptr<T>& p) {
    if (!p)
        return p;
    auto mine = Primitive::get<T>(p->pid);
    if (!mine)
        throw nb::value_error("this primitive was made by an earlier run of the script, which the reload freed");
    return mine;
}

// A primitive with its placement, as at() gives it.
struct Placed {
    PrimitiveInSlide pis;
};

// Any polyscope quantity. Its Python object, of the exact type, is made again when needed.
using AnyQuantity = PolyscopeQuantity<polyscope::Quantity>;
using VertexVectors = PolyscopeQuantity<polyscope::SurfaceVertexVectorQuantity>;
std::map<PrimitiveID, std::function<nb::object()>> quantity_objects;

template <class T>
bool wrapQuantity(nb::handle h, PrimitivePtr& out) {
    if (out || !nb::isinstance<T>(h))
        return false;
    T* q = nb::cast<T*>(h);
    if constexpr (std::is_same_v<T, polyscope::SurfaceVertexVectorQuantity>) {
        out = AddPolyscopeQuantity(q);
    } else {
        auto p = AddPolyscopeQuantity(static_cast<polyscope::Quantity*>(q));
        // the quantity of that name now, because polyscope may have replaced it
        quantity_objects[p->pid] = [w = std::weak_ptr(p)]() -> nb::object {
            auto p = w.lock();
            T* now = p ? dynamic_cast<T*>(p->refresh()) : nullptr;
            return now ? nb::cast(now, nb::rv_policy::reference) : nb::none();
        };
        out = p;
    }
    return true;
}

template <class... T>
PrimitivePtr wrapAnyQuantity(nb::handle h) {
    PrimitivePtr out;
    (wrapQuantity<T>(h, out), ...);
    return out;
}

// A Python function of no argument or of the TimeObject, chosen by its parameters.
template <class R>
std::function<R(const TimeObject&)> wrapTimed(std::shared_ptr<PyCallable> c, R initial) {
    if (arity(c->fn) >= 1)
        return wrapFunction<R, const TimeObject&>(c, initial);
    auto g = wrapFunction<R>(c, initial);
    return [g](const TimeObject&) { return g(); };
}

template <class R>
std::function<R(const TimeObject&)> wrapTimed(nb::callable f, const std::string& label, PrimitiveID owner, R initial) {
    auto c = keep(std::move(f), label);
    c->owner = owner;
    return wrapTimed(c, initial);
}

// The number of values f gives at each frame picks the uniform type, so f is never called before the deck runs.
void bindUniform(Shader& s, const std::string& name, nb::callable f) {
    auto g = wrapTimed<Components>(std::move(f), "the uniform \"" + name + "\"", s.pid, Components{});
    s.bindDynamic(name, std::function<int(const TimeObject&, scalar*)>([g](const TimeObject& t, scalar* v) {
        const Components c = g(t);
        std::copy(c.v.begin(), c.v.end(), v);
        return c.n;
    }));
}

using Texels = nb::ndarray<const float, nb::c_contig, nb::device::cpu>;

// w, h and comps default to the shape (h, w) or (h, w, comps) of the array
void setTexels(Shader& s, const std::string& name, const Texels& data, int w, int h, int comps,
               Shader::Filter f, Shader::Wrap wrap) {
    if (w < 0) {
        w = int(data.ndim() >= 2 ? data.shape(1) : data.shape(0));
        h = int(data.ndim() >= 2 ? data.shape(0) : 1);
    }
    if (comps < 0)
        comps = data.ndim() >= 3 ? int(data.shape(2)) : 1;
    if (size_t(w) * h * comps != data.size())
        throw nb::value_error(("the texture needs " + std::to_string(w * h * comps) + " floats, got " + std::to_string(data.size())).c_str());
    s.setTexture(name, data.data(), w, h, comps, f, wrap);
}

template <class T>
bool writeBuffer(polyscope::Quantity* q, const char* name, int k, const nb::ndarray<const float, nb::c_contig, nb::device::cpu>& a) {
    if (!q->hasManagedBuffer<T>(name))
        return false;
    auto& b = q->getManagedBuffer<T>(name);
    const int got = a.ndim() == 1 ? 1 : int(a.shape(1));
    if (a.ndim() > 2 || got != k || a.shape(0) != b.size()) {
        std::string want = std::to_string(b.size()) + (k == 1 ? "" : ", " + std::to_string(k));
        throw nb::value_error(("this quantity takes an array of shape (" + want + ")").c_str());
    }
    b.setDataHost(reinterpret_cast<const T*>(a.data()), b.size());
    return true;
}

// Replaces the values, vectors, colors or coordinates of a quantity in place.
void updateQuantity(polyscope::Quantity* q, nb::handle values) {
    if (!q)
        throw nb::value_error("this quantity, or its structure, was removed from polyscope");
    nb::object obj = nb::module_::import_("numpy").attr("ascontiguousarray")(values, "dtype"_a = "float32");
    auto a = nb::cast<nb::ndarray<const float, nb::c_contig, nb::device::cpu>>(obj);
    if (writeBuffer<float>(q, "values", 1, a) || writeBuffer<glm::vec3>(q, "values", 3, a) ||
        writeBuffer<glm::vec3>(q, "colors", 3, a) || writeBuffer<glm::vec4>(q, "colors", 4, a) ||
        writeBuffer<glm::vec2>(q, "coords", 2, a))
        return;
    throw nb::type_error("update does not know this kind of quantity, its q attribute does");
}

Vec toEigen(const nb::ndarray<const double, nb::ndim<1>, nb::c_contig, nb::device::cpu>& a) {
    return Eigen::Map<const Vec>(a.data(), Eigen::Index(a.shape(0)));
}

// A callable section of the snippets, called from Python.
struct PySnippetFn {
    Snippet::CallPtr call;
    int nout = 1;
    Components fallback;
};

const std::type_info& defaultUpdaterType() {
    static const std::type_info& t = Mesh().updater.target_type();
    return t;
}

// kept for the whole run, because slope may keep argv
std::vector<std::string> argv_storage;
std::vector<char*> argv_pointers;

} // namespace

namespace {

// A saved script runs again in the same window, where its init() and run() do nothing.
struct HotReload {
    DeckLoader* deck = nullptr;
    path script;
    bool running = false;
    // primitives made by each run of the script, oldest first
    std::vector<std::pair<size_t, size_t>> generations;
    size_t first_pid = 0;
    // true once run() watches the script
    bool watching = false;
} hot;

const char* untilWhen() {
    return hot.watching ? "the script is saved again" : "restart";
}

DeckLoader& live(DeckLoader& d) {
    return hot.running && hot.deck ? *hot.deck : d;
}

// Modules imported from the script's folder, outside any installed package.
std::vector<std::pair<std::string, path>> localModules() {
    std::vector<std::pair<std::string, path>> found;
    const path root = hot.script.parent_path();
    nb::dict modules = nb::borrow<nb::dict>(nb::module_::import_("sys").attr("modules"));
    for (auto [name, mod] : modules) {
        if (!nb::hasattr(mod, "__file__") || mod.attr("__file__").is_none())
            continue;
        const path file = std::filesystem::weakly_canonical(nb::cast<std::string>(mod.attr("__file__")));
        const path rel = file.lexically_relative(root);
        const std::string f = file.string();
        if (rel.empty() || *rel.begin() == ".." || f.find("site-packages") != std::string::npos || file.extension() != ".py")
            continue;
        found.push_back({nb::cast<std::string>(name), file});
    }
    return found;
}

// Takes the primitives of [from, to) out of polyscope and out of the registry, so they are freed.
void forgetRange(size_t from, size_t to, const std::set<PrimitivePtr>& keep = {}) {
    for (size_t i = from; i < to && i < Primitive::primitives.size(); i++) {
        auto& p = Primitive::primitives[i];
        // the next run of the script finds the same viewport by its name
        if (!p || keep.count(p) || std::dynamic_pointer_cast<Viewport>(p))
            continue;
        if (auto poly = std::dynamic_pointer_cast<PolyscopePrimitive>(p))
            poly->unregisterFromPolyscope();
        if (auto shader = std::dynamic_pointer_cast<Shader>(p))
            shader->releaseGL();
        object_names.erase(p->pid);
        python_updaters.erase(p->pid);
        quantity_objects.erase(p->pid);
        p.reset();
    }
}

void releaseCallablesFrom(size_t from, size_t to) {
    for (size_t i = from; i < to && i < live_callables.size(); i++)
        if (auto c = live_callables[i].lock())
            c->fn.reset();
    live_callables.erase(live_callables.begin() + std::min(from, live_callables.size()),
                         live_callables.begin() + std::min(to, live_callables.size()));
}

// The deepest frame of the error in the script or its modules, or where the parse failed.
std::pair<path, int> errorLocation(const nb::python_error& e, const std::vector<path>& files) {
    std::pair<path, int> at{hot.script, 0};
    auto mine = [&](nb::handle f) -> std::optional<path> {
        if (f.is_none())
            return std::nullopt;
        const path p = std::filesystem::weakly_canonical(nb::cast<std::string>(nb::str(f)));
        return std::find(files.begin(), files.end(), p) != files.end() ? std::optional(p) : std::nullopt;
    };
    try {
        for (nb::handle frame : nb::module_::import_("traceback").attr("extract_tb")(e.traceback()))
            if (auto f = mine(frame.attr("filename")))
                at = {*f, nb::cast<int>(frame.attr("lineno"))};
        nb::handle v = e.value();
        if (PyObject_IsInstance(v.ptr(), PyExc_SyntaxError) == 1 && !v.attr("lineno").is_none())
            if (auto f = mine(v.attr("filename")))
                at = {*f, nb::cast<int>(v.attr("lineno"))};
    } catch (const std::exception&) {
    }
    return at;
}

// files the last failure reported, cleared when the next reload starts
std::set<path> reported_files;

void showCallbackError(const std::exception& e) {
    auto* pe = dynamic_cast<const nb::python_error*>(&e);
    if (!pe || !hot.watching)
        return;
    std::vector<path> files{hot.script};
    for (auto& [name, file] : localModules())
        files.push_back(file);
    auto [file, line] = errorLocation(*pe, files);
    if (line <= 0)
        return;
    spdlog::error("[python] error at {}:{}", file.filename().string(), line);
    ReloadErrors::report(file, "python", e.what());
    reported_files.insert(file);
    FileEditor::showLine(file, line);
}

bool reloadScript();

void watchScript() {
    std::vector<path> files{hot.script};
    for (auto& [name, file] : localModules())
        files.push_back(file);
    // so the in-app editor offers them next to the deck
    for (const auto& f : files)
        FileEditor::registerExtra(f);
    hot.deck->watchFiles("python", files, [] { return reloadScript(); });
}

bool reloadScript() {
    nb::gil_scoped_acquire gil;
    DeckLoader& deck = *hot.deck;
    const size_t callables_before = live_callables.size();
    const size_t pid_before = Primitive::primitives.size();
    auto previous = deck.takeRegistry();
    for (const auto& f : reported_files)
        ReloadErrors::clear(f, "python");
    reported_files.clear();
    std::vector<path> files{hot.script};
    // edited modules are read again too
    nb::object modules = nb::module_::import_("sys").attr("modules");
    nb::object cached = nb::module_::import_("importlib.util").attr("cache_from_source");
    // put back if the run fails, so they stay watched while the previous version runs
    std::vector<std::pair<std::string, nb::object>> popped;
    for (auto& [name, file] : localModules()) {
        files.push_back(file);
        if (name == "__main__")
            continue;
        popped.push_back({name, modules.attr("pop")(name, nb::none())});
        // a .pyc misses an edit of the same size made within the same second
        std::error_code ec;
        std::filesystem::remove(nb::cast<std::string>(cached(file.string())), ec);
    }
    hot.running = true;
    try {
        try {
            nb::module_::import_("runpy").attr("run_path")(hot.script.string(), "run_name"_a = "__main__");
        } catch (const nb::python_error& e) {
            auto [file, line] = errorLocation(e, files);
            spdlog::error("[python] error at {}:{}", file.filename().string(), line);
            ReloadErrors::report(file, "python", e.what());
            reported_files.insert(file);
            if (line > 0)
                FileEditor::showLine(file, line);
            throw;
        }
    } catch (const std::exception& e) {
        hot.running = false;
        spdlog::error("[python] {} failed, the slides keep the previous version\n{}", hot.script.filename().string(), e.what());
        if (reported_files.empty()) {
            ReloadErrors::report(hot.script, "python", e.what());
            reported_files.insert(hot.script);
        }
        releaseCallablesFrom(callables_before, live_callables.size());
        forgetRange(pid_before, Primitive::primitives.size());
        deck.restoreRegistry(std::move(previous));
        for (auto& [name, mod] : popped)
            modules[name.c_str()] = mod;
        watchScript();
        return false;
    }
    hot.running = false;
    releaseCallablesFrom(0, callables_before);
    // a generation is freed two reloads later, once it is out of every slide
    hot.generations.push_back({pid_before, Primitive::primitives.size()});
    while (hot.generations.size() > 2) {
        auto [from, to] = hot.generations.front();
        forgetRange(from, to, deck.usedPrimitives());
        hot.generations.erase(hot.generations.begin());
    }
    watchScript();
    spdlog::info("[python] {} reloaded", hot.script.filename().string());
    return true;
}

} // namespace

NB_MODULE(_slope, m) {
    m.doc() = "3D slides on top of your scientific code";

    nb::object sys_modules = nb::module_::import_("sys").attr("modules");
    // if their bindings load first, they register the same types again, and the process aborts
    if (nb::cast<bool>(sys_modules.attr("__contains__")("polyscope_bindings")))
        throw nb::import_error("import slope before polyscope, which then uses the polyscope inside slope");
    auto psb = m.def_submodule("polyscope_bindings", "polyscope bindings sharing slope's polyscope");
    slope_bind_polyscope(psb);
    // so `import polyscope` finds them, imgui and implot included
    sys_modules["polyscope_bindings"] = psb;
    for (const char* sub : {"imgui", "implot"})
        sys_modules[(std::string("polyscope_bindings.") + sub).c_str()] = psb.attr(sub);

    // polyscope-py binds it for point clouds only
    nb::handle surface_mesh = nb::type<polyscope::SurfaceMesh>();
    nb::setattr(surface_mesh, "set_transparency_quantity",
                nb::cpp_function([](polyscope::SurfaceMesh& m, const std::string& name) { m.setTransparencyQuantity(name); },
                                 nb::scope(surface_mesh), nb::name("set_transparency_quantity"), nb::is_method(), "quantity_name"_a));
    nb::setattr(surface_mesh, "clear_transparency_quantity",
                nb::cpp_function([](polyscope::SurfaceMesh& m) { m.clearTransparencyQuantity(); },
                                 nb::scope(surface_mesh), nb::name("clear_transparency_quantity"), nb::is_method()));

    nb::module_::import_("atexit").attr("register")(nb::cpp_function([] { releaseCallables(); }));

    // A wheel built elsewhere carries its shaders and queries next to the module.
    m.def("_useDataDir", [](const std::string& dir) {
        auto pick = [&](std::string& option, const char* env, const char* sub) {
            if (const char* e = std::getenv(env); e && *e)
                option = e;
            else if (!std::filesystem::is_directory(option) && std::filesystem::is_directory(path(dir) / sub))
                option = (path(dir) / sub).string() + "/";
        };
        pick(Options::ShaderPath, "SLOPE_SHADER_PATH", "shaders");
        pick(Options::QueryPath, "SLOPE_QUERY_PATH", "queries");
        pick(Options::DocPath, "SLOPE_DOC_PATH", "docs");
    }, "dir"_a);

    // polyscope's own message does not say what to call
    nb::register_exception_translator([](const std::exception_ptr& p, void*) {
        try {
            std::rethrow_exception(p);
        } catch (const std::runtime_error& e) {
            if (std::string(e.what()).find("Polyscope has not been initialized") == std::string::npos)
                throw;
            PyErr_SetString(PyExc_RuntimeError, "call deck.init(project_name, deck_file) before making 3D objects");
        }
    });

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

    nb::class_<Color>(m, "Color")
        .def(nb::init<>())
        .def(nb::init<float, float, float, float>(), "r"_a, "g"_a, "b"_a, "a"_a = 1)
        .def(nb::init<std::string>(), "label"_a)
        .def("__init__", [](Color* c, const std::string& label, const V4& def) {
            const RGBA d = toRGBA(def);
            new (c) Color(label, ColorType(d.Value.x, d.Value.y, d.Value.z, d.Value.w));
        }, "label"_a, "default"_a)
        .def("isPersistent", &Color::isPersistent)
        .def("getValue", [](const Color& c) {
            auto v = c.getValue();
            return std::array<float, 4>{v.x, v.y, v.z, v.w};
        });

    nb::class_<Placed>(m, "PrimitiveInSlide");

    nb::class_<Options>(m, "Options")
        .def_prop_rw_static("ProjectPath", [](nb::handle) { return Options::ProjectPath; },
                            [](nb::handle, const std::string& p) { Options::ProjectPath = p; })
        // where the shader stdlib and the code highlighting are read from
        .def_prop_rw_static("ShaderPath", [](nb::handle) { return Options::ShaderPath; },
                            [](nb::handle, const std::string& p) { Options::ShaderPath = p; })
        .def_prop_rw_static("QueryPath", [](nb::handle) { return Options::QueryPath; },
                            [](nb::handle, const std::string& p) { Options::QueryPath = p; });

    // ---------- Params
    auto params = nb::class_<Params>(m, "Params");
    nb::enum_<Params::Visible>(params, "Visible")
        // "None" is a Python keyword
        .value("None_", Params::Visible::None)
        .value("Panel", Params::Visible::Panel)
        .value("Handle", Params::Visible::Handle)
        .value("Both", Params::Visible::Both);

    nb::class_<Params::ScalarParam>(m, "ScalarParam")
        .def_prop_ro("value", [](const Params::ScalarParam& h) { return scalar(h); })
        .def("__float__", [](const Params::ScalarParam& h) { return scalar(h); })
        .def("set", &Params::ScalarParam::set, "v"_a)
        .def("show", &Params::ScalarParam::show, "v"_a);
    nb::class_<Params::IntParam>(m, "IntParam")
        .def_prop_ro("value", [](const Params::IntParam& h) { return int(h); })
        .def("__int__", [](const Params::IntParam& h) { return int(h); })
        .def("__index__", [](const Params::IntParam& h) { return int(h); })
        .def("__float__", [](const Params::IntParam& h) { return scalar(int(h)); })
        .def("set", &Params::IntParam::set, "v"_a)
        .def("show", &Params::IntParam::show, "v"_a);
    nb::class_<Params::BoolParam>(m, "BoolParam")
        .def_prop_ro("value", [](const Params::BoolParam& h) { return bool(h); })
        .def("__bool__", [](const Params::BoolParam& h) { return bool(h); })
        .def("set", &Params::BoolParam::set, "v"_a)
        .def("show", &Params::BoolParam::show, "v"_a);
    nb::class_<Params::EnumParam>(m, "EnumParam")
        .def_prop_ro("value", [](const Params::EnumParam& h) { return int(h); })
        .def("__int__", [](const Params::EnumParam& h) { return int(h); })
        .def("__index__", [](const Params::EnumParam& h) { return int(h); })
        // "is" is a Python keyword
        .def("is_", &Params::EnumParam::is, "option"_a)
        .def("choice", &Params::EnumParam::choice)
        .def("set", &Params::EnumParam::set, "v"_a)
        .def("show", &Params::EnumParam::show, "v"_a);
    nb::class_<Params::ColorParam>(m, "ColorParam")
        .def_prop_ro("value", [](const Params::ColorParam& h) { return fromRGBA(*h); })
        .def("set", [](const Params::ColorParam& h, const V4& c) { h.set(toRGBA(c)); }, "v"_a)
        .def("show", &Params::ColorParam::show, "v"_a);
    nb::class_<Params::Vec2Param>(m, "Vec2Param")
        .def_prop_ro("value", [](const Params::Vec2Param& h) { return toArray1(*h); }, nb::rv_policy::move)
        .def("set", [](const Params::Vec2Param& h, const V2& v) { h.set(vec2(v[0], v[1])); }, "v"_a)
        .def("show", &Params::Vec2Param::show, "v"_a);
    // VecParam and DirParam are the same C++ type
    nb::class_<Params::VecParam>(m, "VecParam")
        .def_prop_ro("value", [](const Params::VecParam& h) { return toArray1(*h); }, nb::rv_policy::move)
        .def("set", [](const Params::VecParam& h, const V3& v) { h.set(toVec(v)); }, "v"_a)
        .def("show", &Params::VecParam::show, "v"_a);
    nb::class_<Params::DirParam>(m, "DirParam")
        .def_prop_ro("value", [](const Params::DirParam& h) { return toArray1(*h); }, nb::rv_policy::move)
        .def("set", [](const Params::DirParam& h, const V3& v) { h.set(toVec(v)); }, "v"_a)
        .def("show", &Params::DirParam::show, "v"_a);

    params
        .def_static("Add", &Params::Add, "name"_a, "default"_a, "min"_a = 0, "max"_a = 0)
        .def_static("AddAtLeast", &Params::AddAtLeast, "name"_a, "default"_a, "min"_a = 0)
        .def_static("AddInt", &Params::AddInt, "name"_a, "default"_a, "min"_a = 0, "max"_a = 0)
        .def_static("AddBool", &Params::AddBool, "name"_a, "default"_a)
        .def_static("AddColor", [](const std::string& name, const V4& c) { return Params::AddColor(name, toRGBA(c)); },
                    "name"_a, "default"_a)
        .def_static("AddEnum", &Params::AddEnum, "name"_a, "options"_a, "default"_a)
        .def_static("AddVec2", [](const std::string& name, const V2& v, scalar min, scalar max) {
            return Params::AddVec2(name, vec2(v[0], v[1]), min, max);
        }, "name"_a, "default"_a, "min"_a = 0, "max"_a = 0)
        .def_static("AddVec", [](const std::string& name, const V3& v, scalar min, scalar max) {
            return Params::AddVec(name, toVec(v), min, max);
        }, "name"_a, "default"_a, "min"_a = 0, "max"_a = 0)
        .def_static("AddDir", [](const std::string& name, const V3& v) { return Params::AddDir(name, toVec(v)); },
                    "name"_a, "default"_a)
        .def_static("get", &Params::get, "name"_a, "default"_a, "min"_a = 0, "max"_a = 0)
        .def_static("choice", &Params::choice, "name"_a)
        .def_static("components", &Params::components, "name"_a)
        // None when the name is not registered
        .def_static("read", [](const std::string& name) -> nb::object {
            scalar v[4];
            const int n = Params::read(name, v);
            return n ? toPython(v, n) : nb::none();
        }, "name"_a)
        .def_static("write", [](const std::string& name, nb::handle value) {
            const Components c = fromPython<Components>(value);
            return Params::write(name, c.v.data(), c.n) > 0;
        }, "name"_a, "value"_a)
        .def_static("setVisible", &Params::setVisible, "name"_a, "v"_a);

    // ---------- Snippet
    nb::class_<PySnippetFn>(m, "SnippetFn")
        .def("valid", [](const PySnippetFn& f) { return bool(f.call); })
        .def("__call__", [](const PySnippetFn& f, nb::args args) {
            std::vector<scalar> in;
            std::vector<int> sizes;
            for (nb::handle a : args) {
                const Components c = fromPython<Components>(a);
                if (c.n > 3)
                    throw nb::value_error("a snippet argument has 1, 2 or 3 numbers");
                in.insert(in.end(), c.v.begin(), c.v.begin() + c.n);
                sizes.push_back(c.n);
            }
            if (in.empty())
                in.push_back(0);
            sizes.push_back(0);
            scalar out[4];
            bool ok;
            {
                nb::gil_scoped_release release;
                ok = Snippet::invoke(f.call, in.data(), sizes.data(), int(args.size()), out, f.nout);
            }
            return ok ? toPython(out, f.nout) : toPython(f.fallback.v.data(), f.nout);
        })
        // numpy arrays are walked along their first axis, the other arguments stay fixed
        .def("map", [](const PySnippetFn& f, nb::args args) {
            struct Arg {
                const double* data = nullptr;
                int k = 1;
                Components fixed;
            };
            std::vector<Arg> in_args;
            std::vector<nb::object> keep;
            size_t N = 0;
            bool any_array = false;
            nb::object ascontiguous = nb::module_::import_("numpy").attr("ascontiguousarray");
            for (nb::handle a : args) {
                Arg arg;
                if (nb::ndarray_check(a)) {
                    nb::object obj = ascontiguous(a, "dtype"_a = "float64");
                    keep.push_back(obj);
                    auto arr = nb::cast<nb::ndarray<const double, nb::c_contig, nb::device::cpu>>(obj);
                    if (arr.ndim() < 1 || arr.ndim() > 2 || (arr.ndim() == 2 && (arr.shape(1) < 1 || arr.shape(1) > 3)))
                        throw nb::value_error("map takes arrays of shape (N,), (N, 2) or (N, 3)");
                    const size_t n = arr.shape(0);
                    if (any_array && n != N)
                        throw nb::value_error(("map got arrays of " + std::to_string(N) + " and " + std::to_string(n) + " rows").c_str());
                    N = n;
                    any_array = true;
                    arg.data = arr.data();
                    arg.k = arr.ndim() == 2 ? int(arr.shape(1)) : 1;
                } else {
                    arg.fixed = fromPython<Components>(a);
                    if (arg.fixed.n > 3)
                        throw nb::value_error("a snippet argument has 1, 2 or 3 numbers");
                    arg.k = arg.fixed.n;
                }
                in_args.push_back(arg);
            }
            if (!any_array)
                throw nb::value_error("map needs at least one numpy array, call the function itself otherwise");

            std::vector<int> sizes;
            for (const auto& a : in_args)
                sizes.push_back(a.k);
            sizes.push_back(0);
            const int nout = f.nout;
            double* out = new double[std::max<size_t>(N * nout, 1)];
            {
                nb::gil_scoped_release release;
                std::vector<scalar> in;
                scalar r[4];
                for (size_t row = 0; row < N; ++row) {
                    in.clear();
                    for (const auto& a : in_args) {
                        if (a.data)
                            in.insert(in.end(), a.data + row * a.k, a.data + (row + 1) * a.k);
                        else
                            in.insert(in.end(), a.fixed.v.begin(), a.fixed.v.begin() + a.k);
                    }
                    const bool ok = Snippet::invoke(f.call, in.data(), sizes.data(), int(in_args.size()), r, nout);
                    for (int c = 0; c < nout; ++c)
                        out[row * nout + c] = ok ? r[c] : f.fallback.v[c];
                }
            }
            nb::capsule owner(out, [](void* p) noexcept { delete[] static_cast<double*>(p); });
            if (nout == 1)
                return nb::cast(nb::ndarray<nb::numpy, double, nb::ndim<1>>(out, {N}, owner));
            return nb::cast(nb::ndarray<nb::numpy, double, nb::ndim<2>>(out, {N, size_t(nout)}, owner));
        });

    nb::class_<Snippet>(m, "Snippet")
        // None when the name is unknown or its section failed
        .def_static("get", [](const std::string& name) -> nb::object {
            auto v = Snippet::get(name);
            return v.valid() ? toPython(v.v.data(), v.n) : nb::none();
        }, "name"_a)
        .def_static("get", [](const std::string& name, int want) -> nb::object {
            auto v = Snippet::get(name, want);
            return v.valid() ? toPython(v.v.data(), v.n) : nb::none();
        }, "name"_a, "want"_a)
        .def_static("provides", &Snippet::provides, "name"_a)
        .def_static("names", &Snippet::names)
        .def_static("changed", &Snippet::changed, "name"_a)
        // f() or f(t) gives a number or 1 to 4 numbers
        .def_static("derive", [](const std::string& name, nb::callable f) {
            auto g = wrapTimed<Components>(std::move(f), "the derivation \"" + name + "\"", -1, Components{});
            Snippet::derive(name, Snippet::Derivation([g](const TimeObject& t) {
                const Components c = g(t);
                Snippet::Value v;
                v.v = c.v;
                v.n = c.n;
                return v;
            }));
        }, "name"_a, "f"_a)
        // recomputed only when one of `deps` changed
        .def_static("derive", [](const std::string& name, std::vector<std::string> deps, nb::callable f) {
            auto g = wrapTimed<Components>(std::move(f), "the derivation \"" + name + "\"", -1, Components{});
            Snippet::derive(name, std::move(deps), Snippet::Derivation([g](const TimeObject& t) {
                const Components c = g(t);
                Snippet::Value v;
                v.v = c.v;
                v.n = c.n;
                return v;
            }));
        }, "name"_a, "deps"_a, "f"_a)
        // `returns` is the number of results, as given by the C++ return type
        .def_static("fn", [](const std::string& name, int returns, nb::handle fallback) {
            if (returns < 1 || returns > 3)
                throw nb::value_error("a snippet function returns 1, 2 or 3 numbers");
            PySnippetFn f{Snippet::resolve(name), returns, {}};
            if (!fallback.is_none())
                f.fallback = fromPython<Components>(fallback);
            return f;
        }, "name"_a, "returns"_a = 1, "fallback"_a = nb::none());

    auto snippet_texture = nb::class_<SnippetTexture>(m, "SnippetTexture");
    auto spec = nb::class_<SnippetTexture::Spec>(snippet_texture, "Spec");
    nb::enum_<SnippetTexture::Spec::When>(spec, "When")
        .value("Auto", SnippetTexture::Spec::When::Auto)
        .value("Once", SnippetTexture::Spec::When::Once)
        .value("Always", SnippetTexture::Spec::When::Always);
    spec.def(nb::init<>())
        .def_rw("fn", &SnippetTexture::Spec::fn)
        .def_rw("res_u", &SnippetTexture::Spec::res_u)
        .def_rw("res_v", &SnippetTexture::Spec::res_v)
        .def_prop_rw("u", [](const SnippetTexture::Spec& s) { return V2{s.u(0), s.u(1)}; },
                     [](SnippetTexture::Spec& s, const V2& x) { s.u = vec2(x[0], x[1]); })
        .def_prop_rw("v", [](const SnippetTexture::Spec& s) { return V2{s.v(0), s.v(1)}; },
                     [](SnippetTexture::Spec& s, const V2& x) { s.v = vec2(x[0], x[1]); })
        .def_rw("components", &SnippetTexture::Spec::components)
        .def_rw("when", &SnippetTexture::Spec::when);

    nb::class_<PrimitiveGroup>(m, "PrimitiveGroup")
        .def(nb::init<>())
        .def("__lshift__", [](PrimitiveGroup& g, PrimitivePtr p) -> PrimitiveGroup& { return g << owned(p); }, nb::rv_policy::reference)
        .def("__lshift__", [](PrimitiveGroup& g, const Placed& p) -> PrimitiveGroup& { return g << p.pis; }, nb::rv_policy::reference);

    nb::class_<PolyscopePrimitive, Primitive>(m, "PolyscopePrimitive")
        .def("at", [](PolyscopePrimitive& p, const std::string& label, scalar alpha) { return Placed{p.at(label, alpha)}; },
             "label"_a, "alpha"_a = 1)
        .def("at", [](PolyscopePrimitive& p, scalar alpha) { return Placed{p.at(alpha)}; }, "alpha"_a = 1)
        .def("at", [](PolyscopePrimitive& p, const V3& x, scalar alpha) { return Placed{p.at(toVec(x), alpha)}; },
             "x"_a, "alpha"_a = 1)
        .def("at", [](PolyscopePrimitive& p, scalar x, scalar y, scalar z, scalar alpha) { return Placed{p.at(x, y, z, alpha)}; },
             "x"_a, "y"_a, "z"_a, "alpha"_a = 1)
        .def("setColor", &PolyscopePrimitive::setColor, "c"_a)
        .def("getColor", &PolyscopePrimitive::getColor)
        .def("resetColor", &PolyscopePrimitive::resetColor)
        .def_static("resetColorId", &PolyscopePrimitive::resetColorId)
        .def("getPolyscopeName", &PolyscopePrimitive::getPolyscopeName);

    // slope.In("left", mesh) or slope.In(["main", "left"], mesh.at("spot")), "main" is the full scene
    using Names = std::variant<std::string, std::vector<std::string>>;
    auto viewports = [](const Names& names) {
        std::vector<ViewportPtr> in;
        if (auto* one = std::get_if<std::string>(&names))
            in.push_back(Viewport::Add(*one));
        else
            for (const auto& name : std::get<std::vector<std::string>>(names))
                in.push_back(Viewport::Add(name));
        if (in.empty())
            throw nb::value_error("slope.In needs the name of a viewport");
        return in;
    };
    m.def("In", [viewports](const Names& names, const Placed& p) { return Placed{In(viewports(names), p.pis)}; }, "viewports"_a, "placed"_a);
    m.def("In", [viewports](const Names& names, PolyscopePrimitive& p) { return Placed{In(viewports(names), p.at())}; }, "viewports"_a, "primitive"_a);

    nb::class_<AnyQuantity, Primitive>(m, "PolyscopeQuantity")
        .def_prop_ro("q", [](AnyQuantity& p) { return quantity_objects.at(p.pid)(); })
        .def("update", [](AnyQuantity& p, nb::handle v) { updateQuantity(p.refresh(), v); }, "values"_a);
    nb::class_<VertexVectors, Primitive>(m, "PolyscopeVectorQuantity")
        .def_prop_ro("q", [](VertexVectors& p) { return p.refresh(); }, nb::rv_policy::reference)
        .def("update", [](VertexVectors& p, nb::handle v) { updateQuantity(p.refresh(), v); }, "values"_a);
    nb::class_<Point::VectorQuantity, Primitive>(m, "PointVector")
        .def_prop_ro("q", [](Point::VectorQuantity& p) { return p.refresh(); }, nb::rv_policy::reference);

    namespace ps = polyscope;
    m.def("AddPolyscopeQuantity", [](nb::handle q) {
        auto p = wrapAnyQuantity<
            ps::SurfaceVertexVectorQuantity,
            ps::SurfaceVertexScalarQuantity, ps::SurfaceFaceScalarQuantity, ps::SurfaceEdgeScalarQuantity,
            ps::SurfaceHalfedgeScalarQuantity, ps::SurfaceCornerScalarQuantity, ps::SurfaceTextureScalarQuantity,
            ps::SurfaceVertexColorQuantity, ps::SurfaceFaceColorQuantity, ps::SurfaceTextureColorQuantity,
            ps::SurfaceCornerParameterizationQuantity, ps::SurfaceVertexParameterizationQuantity,
            ps::SurfaceFaceVectorQuantity, ps::SurfaceVertexTangentVectorQuantity, ps::SurfaceFaceTangentVectorQuantity,
            ps::SurfaceOneFormTangentVectorQuantity,
            ps::PointCloudScalarQuantity, ps::PointCloudColorQuantity, ps::PointCloudVectorQuantity,
            ps::PointCloudParameterizationQuantity,
            ps::CurveNetworkNodeScalarQuantity, ps::CurveNetworkEdgeScalarQuantity, ps::CurveNetworkNodeColorQuantity,
            ps::CurveNetworkEdgeColorQuantity, ps::CurveNetworkNodeVectorQuantity, ps::CurveNetworkEdgeVectorQuantity,
            ps::VolumeGridNodeScalarQuantity, ps::VolumeGridCellScalarQuantity,
            ps::VolumeMeshVertexScalarQuantity, ps::VolumeMeshCellScalarQuantity, ps::VolumeMeshVertexColorQuantity,
            ps::VolumeMeshCellColorQuantity, ps::VolumeMeshVertexVectorQuantity, ps::VolumeMeshCellVectorQuantity>(q);
        if (!p)
            throw nb::type_error("AddPolyscopeQuantity takes a quantity of polyscope_bindings");
        return p;
    }, "q"_a);

    m.def("WorldToScreen", [](const V3& x) { return toArray1(WorldToScreen(toVec(x))); }, "x"_a);
    // seen by a viewport, and None when it is not on the slide
    m.def("WorldToScreen", [](const V3& x, const std::string& viewport) -> nb::object {
        const auto v = Viewport::Find(viewport);
        static std::set<std::string> unknown;
        // before the first frame, the deck may not have created the viewport yet
        if (!v && viewport != "main" && Snippet::ready() && unknown.insert(viewport).second)
            spdlog::error("slope.WorldToScreen returns None because no viewport is called \"{}\"", viewport);
        if (!v)
            return viewport == "main" ? nb::cast(toArray1(WorldToScreen(toVec(x)))) : nb::none();
        const auto p = v->toSlide(toVec(x));
        return p ? nb::cast(toArray1(*p)) : nb::none();
    }, "x"_a, "viewport"_a);
    m.def("ScreenToWorld", [](const V2& x) { return toArray1(ScreenToWorld(vec2(x[0], x[1]))); }, "x"_a);

    nb::class_<Point, PolyscopePrimitive>(m, "Point")
        // phi() or phi(t), where t.inner_time is the time of the C++ scalar form
        .def_static("Add", [](nb::callable phi, scalar rad) {
            auto c = keep(std::move(phi));
            auto p = Point::Add(DynamicParam(wrapTimed<vec>(c, vec::Zero())), rad);
            c->owner = p->pid;
            return p;
        }, "phi"_a, "rad"_a = 0.05)
        .def_static("Add", [](const V3& x, scalar rad) { return Point::Add(toVec(x), rad); }, "x"_a, "rad"_a = 0.05)
        .def("addVector", [](Point& p, nb::callable phi, scalar rad) {
            auto c = keep(std::move(phi));
            c->owner = p.pid;
            return p.addVector(DynamicParam(wrapTimed<vec>(c, vec::Zero())), rad);
        }, "phi"_a, "rad"_a = 0.02)
        .def("addVector", [](Point& p, const V3& v, scalar rad) { return p.addVector(toVec(v), rad); }, "v"_a, "rad"_a = 0.02)
        .def("getCurrentPos", [](const Point& p) { return toArray1(p.getCurrentPos()); })
        .def("setPos", [](Point& p, const V3& x) { p.setPos(toVec(x)); }, "x"_a)
        .def_prop_ro("pc", [](Point& p) { return p.pc; }, nb::rv_policy::reference_internal);

    nb::class_<Curve3D, PolyscopePrimitive>(m, "Curve3D")
        // param(s) is sampled once, param(s, t) every frame
        .def_static("Add", [](nb::callable param, int N, bool loop, scalar r) {
            const bool moving = arity(param) >= 2;
            auto c = keep(std::move(param));
            auto curve = moving
                             ? Curve3D::Add(dynamic_curve_param(wrapFunction<vec, scalar, const TimeObject&>(c, vec::Zero())), N, loop, r)
                             : Curve3D::Add(curve_param(wrapFunction<vec, scalar>(c, vec::Zero())), N, loop, r);
            c->owner = curve->pid;
            return curve;
        }, "param"_a, "N"_a = 100, "loop"_a = false, "r"_a = -0.01)
        .def_static("Add", [](const PointsArg& X, bool loop, scalar r) { return Curve3D::Add(X.v, loop, r); },
                    "nodes"_a, "loop"_a = false, "r"_a = -0.01)
        .def("getNodes", [](const Curve3D& c) { return toArray(c.getNodes()); })
        .def("updateNodes", [](Curve3D& c, const PointsArg& X) { c.updateNodes(X.v); }, "X"_a)
        .def("vertexCount", &Curve3D::vertexCount)
        .def_rw("radius", &Curve3D::radius)
        .def_prop_ro("pc", [](Curve3D& c) { return c.pc; }, nb::rv_policy::reference_internal);

    nb::class_<PointCloud, PolyscopePrimitive>(m, "PointCloud")
        .def_static("Add", [](const PointsArg& P, scalar radius) { return PointCloud::Add(P.v, radius); },
                    "P"_a, "radius"_a = -1.)
        .def_static("Add", [](const std::string& file, scalar radius) { return PointCloud::Add(file, radius); },
                    "file"_a, "radius"_a = -1.)
        .def("getPoints", [](const PointCloud& c) { return toArray(c.getPoints()); })
        .def("updateCloud", [](PointCloud& c, const PointsArg& X) { c.updateCloud(X.v); }, "X"_a)
        .def("setRadius", [](PointCloud& c, scalar r) { c.setRadius(r); }, "r"_a)
        .def("normalize", &PointCloud::normalize)
        .def("vertexCount", &PointCloud::vertexCount)
        .def_prop_ro("pc", [](PointCloud& c) { return c.pc; }, nb::rv_policy::reference_internal);

    nb::class_<CurveNetwork, Curve3D>(m, "CurveNetwork")
        .def_static("Add", [](const PointsArg& X, const EdgesArg& E, scalar r) {
            return CurveNetwork::Add(X.v, E.e, r);
        }, "nodes"_a, "E"_a, "r"_a = -0.01)
        .def_static("AddSegments", [](const PointsArg& X, scalar r) { return CurveNetwork::AddSegments(X.v, r); },
                    "nodes"_a, "r"_a = -0.01)
        .def("updateEdges", [](CurveNetwork& c, const EdgesArg& E) { c.updateEdges(E.e); }, "E"_a)
        .def("updateSegments", [](CurveNetwork& c, const PointsArg& X) { c.updateSegments(X.v); }, "V"_a);

    using Floats64 = nb::ndarray<const double, nb::ndim<1>, nb::c_contig, nb::device::cpu>;
    nb::class_<MeshScalarField, Primitive>(m, "MeshScalarField")
        .def_static("Add", [](const Mesh::MeshPtr& mesh, const std::string& name, const Floats64& values, const std::string& colormap) {
            return MeshScalarField::Add(owned(mesh), name, toEigen(values), colormap);
        }, "mesh"_a, "name"_a, "values"_a, "colormap"_a = "viridis")
        .def_rw("color_split", &MeshScalarField::color_split)
        .def("setBaseline", &MeshScalarField::setBaseline, "v"_a)
        .def("getValues", [](const MeshScalarField& f) { return toArray1(Eigen::Map<const Vec>(f.getValues().data(), Eigen::Index(f.getValues().size()))); })
        .def_prop_ro("q", [](const MeshScalarField& f) { return f.getQuantity(); }, nb::rv_policy::reference);

    nb::class_<VectorField, PolyscopePrimitive>(m, "VectorField")
        .def_static("Add", [](const PointsArg& X, const PointsArg& V, scalar l) { return VectorField::Add(X.v, V.v, l); },
                    "X"_a, "V"_a, "l"_a)
        .def_static("AddOnGrid", [](const PointsArg& V) { return VectorField::AddOnGrid(V.v); }, "V"_a)
        // V(x) is called once per grid point
        .def_static("EvalOnGrid", [](nb::callable V, int n, scalar l) {
            return VectorField::EvalOnGrid([&V](vec x) { return fromPython<vec>(V(toArray1(x))); }, n, l);
        }, "V"_a, "n"_a = 10, "l"_a = 1);

    nb::class_<VolumeGrid, PolyscopePrimitive>(m, "VolumeGrid")
        .def_static("Add", nb::overload_cast<int, scalar>(&VolumeGrid::Add), "N"_a, "l"_a)
        .def_static("Add", [](int Nx, int Ny, int Nz, const V3& l, const V3& h) { return VolumeGrid::Add(Nx, Ny, Nz, toVec(l), toVec(h)); },
                    "Nx"_a, "Ny"_a, "Nz"_a, "low"_a, "high"_a)
        .def("getNbVariables", &VolumeGrid::getNbVariables)
        .def("ix", &VolumeGrid::ix, "i"_a, "j"_a, "k"_a)
        // f(x) is called once per grid point
        .def("eval", [](const VolumeGrid& g, nb::callable f) {
            return toArray1(g.eval([&f](vec x) { return nb::cast<double>(f(toArray1(x))); }));
        }, "f"_a)
        .def("interpolate", [](const VolumeGrid& g, const V3& x, const Floats64& values) {
            return g.interpolate(toVec(x), toEigen(values));
        }, "x"_a, "values"_a)
        .def_prop_ro("pc", [](VolumeGrid& g) { return g.pc; }, nb::rv_policy::reference_internal);

    nb::class_<PointCloudTransparencyQuantity, Primitive>(m, "PointCloudTransparencyQuantity")
        .def_static("Add", [](polyscope::PointCloudScalarQuantity* q) { return PointCloudTransparencyQuantity::Add(q); }, "q"_a)
        .def_prop_ro("q", [](PointCloudTransparencyQuantity& p) { return p.refresh(); }, nb::rv_policy::reference);

    auto toPlaced = [](const ScreenPrimitiveInSlide& p) { return Placed{{p.first, p.second}}; };
    nb::class_<ScreenPrimitive, Primitive>(m, "ScreenPrimitive")
        .def("at", [toPlaced](ScreenPrimitive& p, const std::string& label, scalar alpha) { return toPlaced(p.at(label, alpha)); },
             "label"_a, "alpha"_a = 1)
        .def("at", [toPlaced](ScreenPrimitive& p, scalar x, scalar y, scalar alpha) { return toPlaced(p.at(x, y, alpha)); },
             "x"_a, "y"_a, "alpha"_a = 1)
        .def("at", [toPlaced](ScreenPrimitive& p, const V2& x, scalar alpha) { return toPlaced(p.at(vec2(x[0], x[1]), alpha)); },
             "p"_a, "alpha"_a = 1);

    using Floats = nb::ndarray<const double, nb::ndim<1>, nb::c_contig, nb::device::cpu>;
    using Points2 = nb::ndarray<const double, nb::shape<-1, 2>, nb::c_contig, nb::device::cpu>;
    auto shader = nb::class_<Shader, ScreenPrimitive>(m, "Shader");
    nb::enum_<Shader::Filter>(shader, "Filter")
        .value("Nearest", Shader::Filter::Nearest)
        .value("Linear", Shader::Filter::Linear);
    nb::enum_<Shader::Wrap>(shader, "Wrap")
        .value("Clamp", Shader::Wrap::Clamp)
        .value("Repeat", Shader::Wrap::Repeat);
    shader
        .def_static("Add", &Shader::Add, "fragment_source"_a, "w"_a = 0, "h"_a = 0)
        .def_static("FromFile", &Shader::FromFile, "file"_a, "w"_a = 0, "h"_a = 0)
        .def("setResolution", &Shader::setResolution, "w"_a, "h"_a)
        // 1 to 4 numbers make a number or a vector, so a short uniform array goes through setArray
        .def("set", [](Shader& s, const std::string& name, const Floats& a) {
            switch (a.size()) {
            case 1: s.set(name, double(a(0))); break;
            case 2: s.set(name, vec2(a(0), a(1))); break;
            case 3: s.set(name, vec(a(0), a(1), a(2))); break;
            case 4: s.set(name, RGBA(float(a(0)), float(a(1)), float(a(2)), float(a(3)))); break;
            default: s.set(name, std::vector<float>(a.data(), a.data() + a.size()));
            }
        }, "name"_a, "v"_a)
        .def("set", [](Shader& s, const std::string& name, const Points2& a) {
            std::vector<vec2> v(a.shape(0));
            for (size_t i = 0; i < v.size(); i++)
                v[i] = vec2(a(i, 0), a(i, 1));
            s.set(name, v);
        }, "name"_a, "v"_a)
        .def("set", [](Shader& s, const std::string& name, const Points& a) { s.set(name, toVecs(a)); }, "name"_a, "v"_a)
        // a float, vec2 or vec3 uniform array whatever its length, from the shape (N,), (N, 2) or (N, 3)
        .def("setArray", [](Shader& s, const std::string& name, const Floats& a) {
            s.set(name, std::vector<float>(a.data(), a.data() + a.size()));
        }, "name"_a, "v"_a)
        .def("setArray", [](Shader& s, const std::string& name, const Points2& a) {
            std::vector<vec2> v(a.shape(0));
            for (size_t i = 0; i < v.size(); i++)
                v[i] = vec2(a(i, 0), a(i, 1));
            s.set(name, v);
        }, "name"_a, "v"_a)
        .def("setArray", [](Shader& s, const std::string& name, const Points& a) { s.set(name, toVecs(a)); }, "name"_a, "v"_a)
        .def("set", nb::overload_cast<const std::string&, int>(&Shader::set), "name"_a, "v"_a)
        .def("set", nb::overload_cast<const std::string&, double>(&Shader::set), "name"_a, "v"_a)
        .def("set", [](Shader& s, const std::string& name, const V2& v) { s.set(name, vec2(v[0], v[1])); }, "name"_a, "v"_a)
        .def("set", [](Shader& s, const std::string& name, const V3& v) { s.set(name, toVec(v)); }, "name"_a, "v"_a)
        .def("set", [](Shader& s, const std::string& name, const V4& v) { s.set(name, toRGBA(v)); }, "name"_a, "v"_a)
        // f() or f(t) gives a number or 2 to 4 numbers, which pick the uniform type
        .def("bind", [](Shader& s, const std::string& name, nb::callable f) { bindUniform(s, name, std::move(f)); },
             "name"_a, "f"_a)
        .def("bind", [](Shader& s, const std::string& name) { s.bind(name); }, "name"_a)
        .def("bind", [](Shader& s, const std::vector<std::string>& names) {
            for (const auto& n : names)
                s.bind(n);
        }, "names"_a)
        .def("bindInt", [](Shader& s, const std::string& name, nb::callable f) {
            auto g = wrapTimed<Components>(std::move(f), "the uniform \"" + name + "\"", s.pid, Components{});
            s.bindInt(name, std::function<int(const TimeObject&)>([g](const TimeObject& t) { return int(g(t).v[0]); }));
        }, "name"_a, "f"_a)
        .def("unset", &Shader::unset, "name"_a)
        .def("isBound", &Shader::isBound, "name"_a)
        .def("clearUniforms", &Shader::clearUniforms)
        .def("setTexture", [](Shader& s, const std::string& name, const ShaderPtr& src, int a) { s.setTexture(name, owned(src), a); },
             "name"_a, "src"_a, "attachment"_a = 0)
        .def("setTexture", nb::overload_cast<const std::string&, const SnippetTexture::Spec&, Shader::Filter, Shader::Wrap>(&Shader::setTexture),
             "name"_a, "spec"_a, "f"_a = Shader::Filter::Linear, "wrap"_a = Shader::Wrap::Clamp)
        .def("setTexture", nb::overload_cast<const std::string&, const path&, Shader::Filter, Shader::Wrap>(&Shader::setTexture),
             "name"_a, "image_file"_a, "f"_a = Shader::Filter::Linear, "wrap"_a = Shader::Wrap::Clamp)
        .def("setTexture", &setTexels, "name"_a, "data"_a, "w"_a = -1, "h"_a = -1, "comps"_a = -1,
             "f"_a = Shader::Filter::Linear, "wrap"_a = Shader::Wrap::Clamp)
        .def("clearTexture", &Shader::clearTexture, "name"_a)
        .def("setFloatBuffer", &Shader::setFloatBuffer, "on"_a = true)
        .def("setPassesPerFrame", &Shader::setPassesPerFrame, "n"_a)
        .def("setFilter", &Shader::setFilter, "f"_a)
        .def("setWrap", &Shader::setWrap, "w"_a)
        .def("setHidden", &Shader::setHidden, "on"_a = true)
        .def("setTargets", &Shader::setTargets, "n"_a)
        .def("setView", [](Shader& s, const V2& c, scalar half_height) { s.setView(vec2(c[0], c[1]), half_height); },
             "center"_a, "half_height"_a)
        .def("setView", [](Shader& s, const V2& c, const V2& half) { s.setView(vec2(c[0], c[1]), vec2(half[0], half[1])); },
             "center"_a, "half"_a)
        .def("setViewRect", [](Shader& s, const V2& lo, const V2& hi) { s.setViewRect(vec2(lo[0], lo[1]), vec2(hi[0], hi[1])); },
             "lo"_a, "hi"_a)
        // half() gives the half height, or the half size as 2 numbers
        .def("bindView", [](Shader& s, nb::callable center, nb::callable half) {
            const bool both = fromPython<Components>(half()).n >= 2;
            auto c = keep(std::move(center), "the view center");
            c->owner = s.pid;
            auto cf = wrapFunction<vec2>(c, vec2::Zero());
            auto h = keep(std::move(half), "the view size");
            h->owner = s.pid;
            auto hf = wrapFunction<Components>(h, Components{{{1, 1}}, 2});
            if (both)
                s.bindView(cf, std::function<vec2()>([hf] { auto x = hf().v; return vec2(x[0], x[1]); }));
            else
                s.bindView(cf, std::function<scalar()>([hf] { return hf().v[0]; }));
        }, "center"_a, "half"_a)
        .def("worldToScreen", [](const Shader& s, const V2& w) { return toArray1(s.worldToScreen(vec2(w[0], w[1]))); }, "w"_a)
        .def("screenToWorld", [](const Shader& s, const V2& p) { return toArray1(s.screenToWorld(vec2(p[0], p[1]))); }, "p"_a)
        .def("readbackMean", [](const Shader& s, int a) { return fromRGBA(s.readbackMean(a)); }, "attachment"_a = 0)
        .def("setTextureSelf", &Shader::setTextureSelf, "name"_a, "attachment"_a = 0)
        .def("clearTextures", &Shader::clearTextures)
        .def("setChannel", [](Shader& s, int i, const ShaderPtr& src, int a) { s.setChannel(i, owned(src), a); }, "i"_a, "src"_a, "attachment"_a = 0)
        .def("setChannel", nb::overload_cast<int, const path&, Shader::Filter, Shader::Wrap>(&Shader::setChannel),
             "i"_a, "image_file"_a, "f"_a = Shader::Filter::Linear, "wrap"_a = Shader::Wrap::Clamp)
        .def("setChannelSelf", &Shader::setChannelSelf, "i"_a, "attachment"_a = 0)
        .def("clearChannel", &Shader::clearChannel, "i"_a)
        .def("setData", [](Shader& s, int i, const Texels& data, int w, int h, int comps, Shader::Filter f, Shader::Wrap wrap) {
            setTexels(s, Shader::ChannelName(i), data, w, h, comps, f, wrap);
        }, "i"_a, "data"_a, "w"_a = -1, "h"_a = -1, "comps"_a = -1, "f"_a = Shader::Filter::Linear, "wrap"_a = Shader::Wrap::Clamp)
        // the bytes of the array as they are, so the dtype must follow the std430 layout of the shader
        .def("setBuffer", [](Shader& s, int binding, const nb::ndarray<nb::c_contig, nb::device::cpu>& a) {
            s.setBuffer(binding, a.data(), a.nbytes());
        }, "binding"_a, "data"_a)
        .def("allocBuffer", &Shader::allocBuffer, "binding"_a, "bytes"_a)
        // fills `out`, whose size gives the number of bytes read
        .def("readBuffer", [](const Shader& s, int binding, nb::ndarray<nb::c_contig, nb::device::cpu> out) {
            return s.readBuffer(binding, out.data(), out.nbytes());
        }, "binding"_a, "out"_a)
        .def("clearBuffer", &Shader::clearBuffer, "binding"_a)
        .def("clearBufferData", &Shader::clearBufferData, "binding"_a, "value"_a = 0)
        .def("shareBuffer", [](Shader& s, int b, const ShaderPtr& src, int sb) { s.shareBuffer(b, owned(src), sb); }, "binding"_a, "src"_a, "src_binding"_a)
        // RGBA floats of shape (h, w, 4), top row first as in an image, or None before the first frame
        .def("readback", [](const Shader& s, int attachment) -> nb::object {
            std::vector<float> px;
            if (!s.readback(px, attachment))
                return nb::none();
            const size_t w = size_t(s.bufferWidth()), h = px.size() / (4 * std::max<size_t>(w, 1));
            auto* data = new float[px.size()];
            // GL reads bottom row first
            for (size_t r = 0; r < h; r++)
                std::copy_n(px.begin() + (h - 1 - r) * w * 4, w * 4, data + r * w * 4);
            nb::capsule owner(data, [](void* p) noexcept { delete[] static_cast<float*>(p); });
            return nb::cast(nb::ndarray<nb::numpy, float, nb::ndim<3>>(data, {h, w, 4}, owner));
        }, "attachment"_a = 0)
        // y counted from the bottom, as in GL
        .def("readbackPixel", [](const Shader& s, int x, int y, int a) { return fromRGBA(s.readbackPixel(x, y, a)); },
             "x"_a, "y"_a, "attachment"_a = 0)
        .def("useSceneDepth", &Shader::useSceneDepth, "on"_a = true)
        .def("bufferWidth", &Shader::bufferWidth)
        .def("bufferHeight", &Shader::bufferHeight);

    nb::class_<Mesh, PolyscopePrimitive>(m, "Mesh")
        .def_static("Add", [](const PointsArg& V, const FacesArg& F, bool smooth) { return Mesh::Add(V.v, F.f, smooth); },
                    "V"_a, "F"_a, "smooth"_a = true)
        .def_static("Add", nb::overload_cast<const std::string&, bool>(&Mesh::Add), "objfile"_a, "smooth"_a = true)
        .def("updateMesh", [](Mesh& mesh, const PointsArg& X) {
            if (X.v.size() != mesh.vertexCount())
                throw std::invalid_argument("updateMesh needs " + std::to_string(mesh.vertexCount()) + " vertices, got " + std::to_string(X.v.size()));
            mesh.updateMesh(X.v);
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
            if (hot.running)
                return;
            if (deck.ownsSlideshow())
                throw std::runtime_error("deck.init() was already called");
            if (!argv)
                argv = nb::cast<std::vector<std::string>>(nb::module_::import_("sys").attr("argv"));
            argv_storage = *argv;
            if (std::find(argv_storage.begin(), argv_storage.end(), "--export_web") != argv_storage.end())
                throw std::runtime_error("--export_web works for C++ decks only, Python decks cannot be exported to the web yet");
            if (argv_storage.empty())
                argv_storage.push_back("python");
            // a script's folder is its project, else the working directory (python -c, Jupyter)
            const path arg0 = std::filesystem::absolute(argv_storage[0]);
            const std::string a0 = arg0.string();
            std::error_code ec;
            const path package = path(nb::cast<std::string>(nb::module_::import_("slope").attr("__file__"))).parent_path();
            const bool from_module = std::filesystem::equivalent(arg0, package / "__main__.py", ec);
            const bool from_script = !from_module && arg0.extension() == ".py" && std::filesystem::exists(arg0) &&
                                     a0.find("site-packages") == std::string::npos && a0.find("dist-packages") == std::string::npos;
            if (std::find(argv_storage.begin(), argv_storage.end(), "--project_path") == argv_storage.end()) {
                argv_storage.push_back("--project_path");
                argv_storage.push_back(from_script ? arg0.parent_path().string() : std::filesystem::current_path().string());
            }
            NewProject::Args launcher;
            if (from_script)
                launcher = {nb::cast<std::string>(nb::module_::import_("sys").attr("executable")), a0};
            if (from_module) {
                launcher = {nb::cast<std::string>(nb::module_::import_("sys").attr("executable")), "-m", "slope"};
                // no program file, so the cache goes in the project
                argv_storage[0] = "";
            }
            NewProject::setLauncher(launcher);
            argv_pointers.clear();
            for (auto& a : argv_storage)
                argv_pointers.push_back(a.data());
            argv_pointers.push_back(nullptr);
            deck.init(project_name, deck_file, int(argv_storage.size()), argv_pointers.data());
            hot.deck = &deck;
            hot.script = from_script ? std::filesystem::weakly_canonical(arg0) : path();
            hot.first_pid = Primitive::primitives.size();
        }, "project_name"_a, "deck_file"_a, "argv"_a = nb::none())
        .def("registerObject", [](DeckLoader& deck, const std::string& name, PrimitivePtr ptr) {
            object_names[ptr->pid] = name;
            live(deck).registerObject(name, owned(ptr));
        }, "name"_a, "primitive"_a)
        .def("registerObject", [](DeckLoader& deck, const std::string& name, const Placed& p) {
            object_names[p.pis.first->pid] = name;
            live(deck).registerObject(name, p.pis);
        }, "name"_a, "placed"_a)
        .def("registerObject", [](DeckLoader& deck, const std::string& name, const PrimitiveGroup& g) {
            live(deck).registerObject(name, g);
        }, "name"_a, "group"_a)
        // placer() gives relative screen coordinates, y down, as WorldToScreen does
        .def("registerPlacer", [](DeckLoader& deck, const std::string& name, nb::callable placer) {
            auto c = keep(std::move(placer), "the placer \"" + name + "\"");
            live(deck).registerPlacer(name, wrapFunction<vec2>(c, vec2::Zero()));
        }, "name"_a, "placer"_a)
        .def("run", [](DeckLoader& deck) {
            if (hot.running)
                return;
            if (!deck.ownsSlideshow())
                throw std::runtime_error("call deck.init(project_name, deck_file) before deck.run()");
            // a script started from a file runs again when it is saved
            if (&deck == hot.deck && !Options::ExportMode && hot.script.extension() == ".py" && std::filesystem::exists(hot.script)) {
                hot.generations.push_back({hot.first_pid, Primitive::primitives.size()});
                hot.watching = true;
                watchScript();
            }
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
