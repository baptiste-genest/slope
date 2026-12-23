#include "content/screen_primitives/media/Video.h"
#include "content/config/ExternalTools.h"

#include "content/config/Options.h"
#include "content/config/io.h"

#include "imgui.h"
#include "slides/capture/screenshot.h"
#include "slides/ui/DragEditor.h"
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// its gif part reads one frame at a time, which only the implementation gives
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_GIF
#include "extern/stb_image.h"
// No ffmpeg in a page, the browser decodes. web/shell.html opened the files, each Video plays its own <video>.
EM_JS(void, slope_video_probe, (const char* file, double* out), {
    const v = Module.videos[UTF8ToString(file)];
    if (v && v.videoWidth) HEAPF64.set([v.videoWidth, v.videoHeight, v.duration], out >> 3);
});
EM_JS(int, slope_video_open, (const char* file, int loop), {
    const v = document.createElement('video');
    v.muted = v.playsInline = true; // a page may not start a video with sound
    v.preload = 'auto';
    v.loop = !!loop;
    v.src = Module.videos[UTF8ToString(file)].src;
    return (Module.playing ||= []).push(v) - 1;
});
// true once the clip is over
EM_JS(int, slope_video_frame, (int id, int texture, int play, double speed), {
    const v = Module.playing[id];
    if (speed > 0) v.playbackRate = Math.min(Math.max(speed, 0.0625), 16);
    if (!play || speed <= 0) v.pause();
    else if (v.paused && !v.ended) v.play().catch(() => {});
    if (v.readyState >= 2 && !v.seeking && v.shownTime !== v.currentTime) {
        v.shownTime = v.currentTime;
        GLctx.bindTexture(GLctx.TEXTURE_2D, GL.textures[texture]);
        GLctx.texImage2D(GLctx.TEXTURE_2D, 0, GLctx.RGBA, GLctx.RGBA, GLctx.UNSIGNED_BYTE, v);
    }
    return v.ended ? 1 : 0;
});
EM_JS(void, slope_video_rewind, (int id), {
    Module.playing[id].pause();
    Module.playing[id].currentTime = 0;
});
#endif

namespace slope {

size_t Video::MemoryBudget = 96u << 20;

namespace {

// ffmpeg without a shell, and with a pid to kill it, which popen() does not give
#ifdef _WIN32
struct Child {
    HANDLE out = nullptr;
    HANDLE process = nullptr;
    // also holds the real ffmpeg a scoop shim starts
    HANDLE job = nullptr;
    bool running() const { return job != nullptr; }
};

// CommandLineToArgvW must give back the same argv
void appendQuoted(std::string& cmd, const std::string& arg) {
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) {
        cmd += arg;
        return;
    }
    cmd += '"';
    for (size_t i = 0;; ++i) {
        size_t slashes = 0;
        while (i < arg.size() && arg[i] == '\\') {
            ++slashes;
            ++i;
        }
        if (i == arg.size()) {
            cmd.append(slashes * 2, '\\');
            break;
        }
        if (arg[i] == '"')
            cmd.append(slashes * 2 + 1, '\\');
        else
            cmd.append(slashes, '\\');
        cmd += arg[i];
    }
    cmd += '"';
}

bool spawn(const std::vector<std::string>& args, Child& c) {
    std::string cmd;
    for (const auto& a : args) {
        if (!cmd.empty()) cmd += ' ';
        appendQuoted(cmd, a);
    }

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 1u << 20)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, 0, nullptr);

    // never the pipe of another stream
    HANDLE inherit[2] = {wr, nul};
    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
    std::vector<char> attr_buf(attr_size);
    auto attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
    bool ok = InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size) &&
              UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
                                        (nul != INVALID_HANDLE_VALUE ? 2 : 1) * sizeof(HANDLE),
                                        nullptr, nullptr);

    STARTUPINFOEXA si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = wr;
    si.StartupInfo.hStdInput = nul;
    si.StartupInfo.hStdError = nul; // ffmpeg cries "broken pipe" on every seek
    si.lpAttributeList = attrs;

    // suspended until it is in the job
    PROCESS_INFORMATION pi{};
    ok = ok && CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                              CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                              nullptr, nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(attrs);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        return false;
    }

    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !AssignProcessToJobObject(job, pi.hProcess)) {
        TerminateProcess(pi.hProcess, 1);
        if (job) CloseHandle(job);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(rd);
        return false;
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    c.out = rd;
    c.process = pi.hProcess;
    c.job = job;
    return true;
}

// bytes read, 0 once ffmpeg closed its end
size_t readSome(const Child& c, uint8_t* dst, size_t n) {
    DWORD got = 0;
    if (!ReadFile(c.out, dst, DWORD(std::min<size_t>(n, 1u << 30)), &got, nullptr)) return 0;
    return got;
}

// ends a blocked read
void signalKill(const Child& c) {
    if (c.job) TerminateJobObject(c.job, 1);
}

void reap(Child& c, bool kill) {
    CloseHandle(c.out);
    if (kill) signalKill(c);
    WaitForSingleObject(c.process, INFINITE);
    CloseHandle(c.process);
    CloseHandle(c.job);
    c = Child{};
}
#else
struct Child {
    pid_t pid = -1;
    int fd = -1;
    bool running() const { return pid > 0; }
};

bool spawn(const std::vector<std::string>& args, Child& c) {
    // built before the fork, allocating between fork and exec is not legal
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& a : args)
        argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    int p[2];
    if (pipe(p) != 0) return false;

    pid_t child = fork();
    if (child < 0) {
        close(p[0]);
        close(p[1]);
        return false;
    }

    if (child == 0) {
        dup2(p[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO); // ffmpeg cries "broken pipe" on every seek
            if (devnull > 2) close(devnull);
        }
        close(p[0]);
        if (p[1] > 2) close(p[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(p[1]);
    c.pid = child;
    c.fd = p[0];
    return true;
}

// bytes read, 0 once ffmpeg closed its end
size_t readSome(const Child& c, uint8_t* dst, size_t n) {
    while (true) {
        ssize_t r = ::read(c.fd, dst, n);
        if (r >= 0) return size_t(r);
        if (errno != EINTR) return 0;
    }
}

// ends a blocked read, a 4K frame can be 100 ms away
void signalKill(const Child& c) {
    if (c.pid > 0) ::kill(c.pid, SIGKILL);
}

void reap(Child& c, bool kill) {
    ::close(c.fd);
    if (kill) signalKill(c); // no-op once it has exited on its own
    int st;
    while (::waitpid(c.pid, &st, 0) < 0 && errno == EINTR) {
    }
    c = Child{};
}
#endif

// a pipe read returns whatever is buffered, which is never a whole 4K frame
bool readFull(const Child& c, uint8_t* dst, size_t n) {
    size_t got = 0;
    while (got < n) {
        size_t r = readSome(c, dst + got, n - got);
        if (r == 0) return false;
        got += r;
    }
    return true;
}

std::string runCapture(const std::vector<std::string>& args) {
    Child c;
    if (!spawn(args, c)) return {};

    std::string out;
    uint8_t buf[512];
    while (size_t r = readSome(c, buf, sizeof(buf)))
        out.append(reinterpret_cast<const char*>(buf), r);
    reap(c, false);
    return out;
}

double parseRate(const std::string& s) {
    auto slash = s.find('/');
    if (slash == std::string::npos) return std::atof(s.c_str());
    double num = std::atof(s.substr(0, slash).c_str());
    double den = std::atof(s.substr(slash + 1).c_str());
    return (den > 0) ? num / den : 0;
}

bool sane(const std::string& v) { return !v.empty() && v != "N/A" && v != "0/0"; }

bool hasExtension(const std::string& file, std::initializer_list<const char*> list) {
    std::string e = path(file).extension().string();
    for (char& c : e)
        c = char(std::tolower((unsigned char)c));
    return std::find(list.begin(), list.end(), e) != list.end();
}

} // namespace

#ifdef __EMSCRIPTEN__
// A <video> plays no gif, so frames are decoded here, one at a time.
struct Video::GifReader {
    std::vector<unsigned char> file;
    std::vector<double> ends; // when each frame is over, in seconds
    int width = 0, height = 0;
    int shown = -1;
    stbi__context in{};
    stbi__gif gif{};

    explicit GifReader(const std::string& name) {
        std::ifstream f(name, std::ios::binary);
        file.assign(std::istreambuf_iterator<char>(f), {});
        scan();
    }
    GifReader(const GifReader&) = delete;
    ~GifReader() { rewind(); }

    int byte(size_t i) const { return i < file.size() ? file[i] : 0; }
    int word(size_t i) const { return byte(i) | byte(i + 1) << 8; }
    static size_t table(int flags) { return flags & 0x80 ? size_t(3) << ((flags & 7) + 1) : 0; }

    // walks the blocks for the size and the delays, without decoding
    void scan() {
        if (file.size() < 13 || std::memcmp(file.data(), "GIF8", 4) != 0) return;
        width = word(6);
        height = word(8);
        size_t i = 13 + table(byte(10));
        double delay = 0, end = 0;
        while (i < file.size()) {
            const int tag = byte(i++);
            if (tag == 0x21) {
                if (byte(i++) == 0xF9) delay = word(i + 2) / 100.;
            } else if (tag == 0x2C) {
                i += 9 + table(byte(i + 8)) + 1;
                ends.push_back(end += delay < 0.02 ? 0.1 : delay); // as ffmpeg and browsers do
            } else
                break;
            while (const int n = byte(i++))
                i += n;
        }
    }

    void rewind() {
        STBI_FREE(gif.out);
        STBI_FREE(gif.background);
        STBI_FREE(gif.history);
        gif = {};
        shown = -1;
    }

    // Frames marked 2 are erased, stb_image puts back what was under them. Those marked 3 it does right.
    void undoFrame() {
        if (((gif.eflags >> 2) & 7) != 2) return;
        for (int i = 0; i < width * height; ++i)
            if (gif.history[i]) std::memset(gif.out + 4 * i, 0, 4);
        gif.eflags &= ~0x1C;
    }

    // pixels of the frame at that time, null when they are already in the texture
    const unsigned char* at(double time) {
        const int want = std::min(int(std::upper_bound(ends.begin(), ends.end(), time) - ends.begin()), int(ends.size()) - 1);
        if (want == shown) return nullptr;
        if (want < shown) rewind();
        const unsigned char* px = nullptr;
        while (shown < want) {
            if (shown < 0) stbi__start_mem(&in, file.data(), int(file.size()));
            else undoFrame();
            int comp = 0;
            px = stbi__gif_load_next(&in, &gif, &comp, 4, nullptr);
            if (!px || px == (const unsigned char*)&in) {
                ends.resize(std::max(shown + 1, 1)); // a damaged end, what was read keeps playing
                return nullptr;
            }
            ++shown;
        }
        return px;
    }
};
#endif

// probing
// both durations, matroska leaves the stream one at N/A
VideoInfo probeVideo(const std::string& file) {
    VideoInfo info;
#ifdef __EMSCRIPTEN__
    if (hasExtension(file, {".gif"})) {
        const Video::GifReader gif(file);
        if (gif.ends.empty()) return info;
        info.width = gif.width;
        info.height = gif.height;
        info.nb_frames = int64_t(gif.ends.size());
        info.duration = gif.ends.back();
        info.fps = double(info.nb_frames) / info.duration;
        return info;
    }
    double v[3] = {0, 0, 0};
    slope_video_probe(file.c_str(), v);
    info.width = int(v[0]);
    info.height = int(v[1]);
    info.duration = v[2];
    info.fps = 30; // the browser does not tell, and plays by time and not by frame
    return info;
#endif
    std::string raw = runCapture({toolPath(Tool::FFprobe), "-v", "error", "-select_streams", "v:0",
                                  "-show_entries", "stream=width,height,r_frame_rate,avg_frame_rate,duration,nb_frames",
                                  "-show_entries", "format=duration",
                                  "-of", "default=nw=1", file});

    if (raw.empty()) {
        spdlog::error("[video] {} could not read {}, missing file or no video stream?",
                      toolPath(Tool::FFprobe), file);
        return info;
    }

    double stream_duration = 0, format_duration = 0;
    std::string avg_rate, r_rate;
    std::istringstream in(raw);
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        while (!val.empty() && (val.back() == '\r' || val.back() == ' '))
            val.pop_back();
        if (!sane(val)) continue;

        if (key == "width")
            info.width = std::atoi(val.c_str());
        else if (key == "height")
            info.height = std::atoi(val.c_str());
        else if (key == "nb_frames")
            info.nb_frames = std::atoll(val.c_str());
        else if (key == "r_frame_rate")
            r_rate = val;
        else if (key == "avg_frame_rate")
            avg_rate = val;
        // the stream's duration comes first, then the container's
        else if (key == "duration") {
            if (stream_duration == 0)
                stream_duration = std::atof(val.c_str());
            else
                format_duration = std::atof(val.c_str());
        }
    }

    // r_frame_rate can be absurd on a variable frame rate file, such as 1000/1
    for (const std::string& cand : {avg_rate, r_rate}) {
        double f = parseRate(cand);
        if (f > 0 && f < 1000) {
            info.fps = f;
            info.fps_str = cand;
            break;
        }
    }

    info.duration = (stream_duration > 0) ? stream_duration : format_duration;
    if (info.duration == 0 && info.nb_frames > 0 && info.fps > 0)
        info.duration = double(info.nb_frames) / info.fps;
    return info;
}

// the queue
struct Video::Frame {
    int64_t index = -1;
    std::vector<uint8_t> rgba;
};

// shared with the decode thread, so a seek drops a stream without joining it
struct Video::Stream {
    std::mutex m;
    std::condition_variable room; // decoder waits for queue space
    std::deque<Frame> ready;
    std::vector<std::vector<uint8_t>> pool; // recycled frame buffers
    bool stop = false;
    bool eof = false;
    size_t frame_bytes = 0;
    size_t max_queued = 4;
    int64_t stride = 1; // native frames between two frames it emits
    Child child;

    // frame the render thread wants, older ones are dropped
    int64_t target = -1;
    int64_t discarded = 0;
    int64_t produced = 0; // tells a working stream from a stillborn one
};

// construction
// shared by Video::Add and Gif::Add, T is the class built
template <class T>
static std::shared_ptr<T> probeAndBuild(const std::string& file, int decode_width, bool loop, bool autoplay) {
    std::string path = formatPath(file);
    VideoInfo info = probeVideo(path);

    if (!Options::WebExport.empty() && !hasExtension(path, {".mp4", ".mov", ".webm", ".gif"}))
        Options::WebProblems.insert("video " + path + ", a browser plays mp4, webm and gif");
#ifdef __EMSCRIPTEN__
    // one missing clip must not stop a published deck
    if (!info.valid()) {
        spdlog::error("[video] this browser cannot play {}", path);
        return NewPrimitive<T>(path, info, 0, 0, loop, autoplay);
    }
#endif
    if (!info.valid())
        throw std::runtime_error("[video] \"" + path + "\" is missing or has no video stream "
                                                       "(read with " +
                                 toolPath(Tool::FFprobe) + ")");

    // never decode more pixels than the screen shows
    int cap = (decode_width > 0) ? decode_width : int(Options::ScreenResolutionWidth);
    int w = std::min(cap, info.width);
    int h = int(std::lround(double(w) * info.height / info.width));
    w -= w & 1;
    h -= h & 1; // keep it even, scale filters prefer it
    w = std::max(w, 2);
    h = std::max(h, 2);

    spdlog::info("[video] {}, {}x{} @ {:.3f} fps, {:.2f} s -> decoding {}x{}",
                 path, info.width, info.height, info.fps, info.duration, w, h);

    return NewPrimitive<T>(path, info, w, h, loop, autoplay);
}

VideoPtr Video::Add(const std::string& file, int decode_width, bool loop, bool autoplay) {
    return probeAndBuild<Video>(file, decode_width, loop, autoplay);
}

GifPtr Gif::Add(std::string filename, int fps, scalar scale, bool loop, int decode_width, bool autoplay) {
    auto g = probeAndBuild<Gif>(filename, decode_width, loop, autoplay);
    g->setFps(fps);
    g->scale = scale;
    return g;
}

Video::Video(const std::string& path, const VideoInfo& info,
             int w, int h, bool loop, bool autoplay)
    : path_(path), info_(info), w_(w), h_(h), loop_(loop),
      autoplay_(autoplay), playing_(autoplay) {
    if (!info_.valid()) return;

    total_frames_ = (info_.nb_frames > 0)
                        ? info_.nb_frames
                        : int64_t(std::llround(info_.duration * info_.fps));
    if (total_frames_ < 0) total_frames_ = 0;

    // one texture, allocated once, refilled in place for the whole clip
    tex_.width = w_;
    tex_.height = h_;
    glGenTextures(1, &tex_.texture);
    glBindTexture(GL_TEXTURE_2D, tex_.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w_, h_, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);

    // no decoder here, a slide the talk never reaches costs nothing
}

Video::~Video() {
    closeStream();
    // primitives outlive the window, deleting a texture then hits a dead context
    if (tex_.texture && glfwGetCurrentContext())
        glDeleteTextures(1, &tex_.texture);
}

// the decode side
void Video::killStream(const std::shared_ptr<Stream>& s) {
    if (!s) return;
    {
        std::lock_guard<std::mutex> lk(s->m);
        s->stop = true;
        // under the reaper's lock, so no recycled pid is hit
        signalKill(s->child);
    }
    s->room.notify_all(); // the decode thread holds the last reference
}

void Video::closeStream() {
#ifdef __EMSCRIPTEN__
    if (element_ >= 0)
        slope_video_rewind(element_);
#endif
    killStream(stream_);
    killStream(warm_);
    stream_.reset();
    warm_.reset();

    shown_ = -1;
    seek_pending_ = false;
    queue_depth_ = 0;
}

void Video::setFps(double fps) {
    if (fps <= 0 || info_.fps <= 0) return;
    const scalar sp = scalar(fps / info_.fps);
    speed = [sp] { return sp; };
}

int64_t Video::strideFor(double sp) {
    return std::clamp<int64_t>(int64_t(std::llround(std::abs(sp))), 1, 16);
}

// the rate is a rational, so dividing it is multiplying its denominator
std::string Video::dividedRate(int64_t stride) const {
    if (info_.fps_str.empty() || stride <= 1) return info_.fps_str;
    const auto slash = info_.fps_str.find('/');
    const std::string num = (slash == std::string::npos) ? info_.fps_str
                                                         : info_.fps_str.substr(0, slash);
    const long long den = (slash == std::string::npos)
                              ? 1
                              : std::atoll(info_.fps_str.c_str() + slash + 1);
    if (den <= 0) return info_.fps_str;
    return num + "/" + std::to_string(den * stride);
}

bool Video::cooledDown() const {
    return (std::chrono::steady_clock::now() - last_seek_) > std::chrono::seconds(1);
}

int64_t Video::wrap(int64_t frame) const {
    if (total_frames_ <= 0) return frame;
    int64_t f = frame % total_frames_;
    return (f < 0) ? f + total_frames_ : f;
}

// -stream_loop restarts at 0 and not at -ss, so file frame = wrap(index)
void Video::seek(int64_t start_frame) {
    // before the attempt, a failed spawn must cool down too
    last_seek_ = std::chrono::steady_clock::now();
    restart_now_ = false;
    if (!isValid()) return;

    auto s = startStream(start_frame);
    if (!s) return;
    ++seeks_;

    // the old stream plays until the new one has a frame, an export swaps at once
    if (stream_ && shown_ >= 0 && !Options::ExportMode) {
        killStream(warm_);
        warm_ = s;
        warm_base_ = start_frame;
        return;
    }

    killStream(stream_);
    killStream(warm_);
    warm_.reset();
    stream_ = s;
    next_index_ = start_frame;
    stream_base_ = start_frame;
    seek_pending_ = true;
    shown_ = -1;
    queue_depth_ = 0;
}

// its first frame is the signal, until then the old stream is what is shown
void Video::promoteWarmStream(int64_t want) {
    bool ready = false, dead = false;
    {
        std::lock_guard<std::mutex> lk(warm_->m);
        ready = !warm_->ready.empty() && warm_->ready.front().index <= want;
        dead = warm_->eof && warm_->ready.empty();
        if (ready) warm_->target = want;
    }
    if (dead) {
        killStream(warm_);
        warm_.reset();
        return;
    }
    if (!ready) return;

    killStream(stream_);
    stream_ = warm_;
    warm_.reset();
    stream_base_ = warm_base_;
    next_index_ = warm_base_;
    seek_pending_ = true;
    queue_depth_ = 0;
}

// budget bytes and derive the length, 8 frames of 4K would be 264 MB
size_t Video::queueLimit(size_t frame_bytes) const {
    return std::clamp<size_t>(MemoryBudget / frame_bytes, 2, 8);
}

std::vector<std::string> Video::inputArgs(int64_t start_frame) const {
    double t0 = 0;
    if (total_frames_ > 0)
        t0 = double(wrap(start_frame)) / info_.fps;
    else if (info_.duration > 0)
        t0 = std::min(double(start_frame) / info_.fps, info_.duration);
    // with neither, -ss could land past the end, so start from the top

    std::vector<std::string> args{toolPath(Tool::FFmpeg), "-nostdin", "-loglevel", "error"};
    if (loop_) {
        args.push_back("-stream_loop");
        args.push_back("-1");
    }
    if (t0 > 0.001) {
        args.push_back("-ss");
        args.push_back(std::to_string(t0));
    }
    args.insert(args.end(), {"-i", path_, "-an", "-sn", "-dn"});
    return args;
}

std::shared_ptr<Video::Stream> Video::startStream(int64_t start_frame) {
    if (hasTimeline() && total_frames_ == 0 && !warned_no_duration_) {
        warned_no_duration_ = true;
        spdlog::warn("[video] {} reports no duration, playback is fine but seeking "
                     "inside it can only restart the clip",
                     path_);
    }

    auto s = std::make_shared<Stream>();
    s->stride = hasTimeline() ? strideFor(double(speed())) : 1;
    s->frame_bytes = size_t(w_) * size_t(h_) * 4;
    s->max_queued = queueLimit(s->frame_bytes);

    std::vector<std::string> args = inputArgs(start_frame);
    if (w_ != info_.width || h_ != info_.height)
        args.insert(args.end(), {"-vf", "scale=" + std::to_string(w_) + ":" + std::to_string(h_)});
    // constant output rate, a variable one breaks index -> index/fps
    const std::string rate = dividedRate(s->stride);
    if (!rate.empty()) {
        args.push_back("-r");
        args.push_back(rate);
    }
    args.insert(args.end(), {"-f", "rawvideo", "-pix_fmt", "rgba", "pipe:1"});

    Child c;
    if (!spawn(args, c)) {
        spdlog::error("[video] could not start {}", toolPath(Tool::FFmpeg));
        return nullptr;
    }
    s->child = c;
    s->target = start_frame;

    int64_t base = start_frame;
    std::thread([s, base] { decodeLoop(s, base); }).detach();
    return s;
}

void Video::decodeLoop(std::shared_ptr<Stream> s, int64_t base) {
    const Child reader = s->child;
    const int64_t stride = s->stride;
    int64_t index = base;

    while (true) {
        std::vector<uint8_t> buf;
        {
            std::unique_lock<std::mutex> lk(s->m);
            // a full queue only holds it back while it is not behind
            s->room.wait(lk, [&] {
                return s->stop || s->ready.size() < s->max_queued || index < s->target;
            });
            if (s->stop) break;
            if (!s->pool.empty()) {
                buf = std::move(s->pool.back());
                s->pool.pop_back();
            }
        }
        buf.resize(s->frame_bytes);

        // outside the lock, the render thread keeps draining the queue
        if (!readFull(reader, buf.data(), s->frame_bytes)) {
            std::lock_guard<std::mutex> lk(s->m);
            s->eof = true;
            break;
        }

        std::lock_guard<std::mutex> lk(s->m);
        if (s->stop) break;
        // late and something newer is queued, lateness alone would drop every frame
        if (index < s->target && !s->ready.empty()) {
            index += stride;
            ++s->discarded;
            s->pool.push_back(std::move(buf));
            continue;
        }
        ++s->produced;
        s->ready.push_back(Frame{index, std::move(buf)});
        index += stride;
    }

    Child c;
    {
        std::lock_guard<std::mutex> lk(s->m);
        c = s->child;
        s->child = Child{}; // from here on closeStream() will not signal it
    }
    if (c.running()) reap(c, true);
}

// the presentation side
void Video::draw(const TimeObject& t, const StateInSlide& sis) { step(t, sis); }
void Video::playIntro(const TimeObject& t, const StateInSlide& sis) { step(t, sis); }
void Video::playOutro(const TimeObject& t, const StateInSlide& sis) { step(t, sis); }

// an unplayable file has no texture, and its -1 size would poison every box
Primitive::Size Video::getSize() const {
    return isValid() ? Image::getScaledSize(tex_, scale) : Size::Zero();
}

// leaving the slide kills the decoder, the next appearance starts from zero
void Video::forceDisable() {
    closeStream();
    finished_ = false;
    playing_ = autoplay_;
    media_time_ = 0;
    last_inner_ = -1;
    restart_now_ = false;
}

void Video::step(const TimeObject& t, const StateInSlide& sis) {
    if (!isValid()) return;
    handleClick(sis);
    sync(t);
    display(sis);
    if (!playing_ && show_play_overlay && !Options::ExportMode) drawPlayOverlay(sis);
    if (show_stats) {
        drawStats();
        logStats(t);
    }
}

// integrated, not inner_time * speed, which jumps back on a slowdown
int64_t Video::wantedFrame(const TimeObject& t) {
    const double inner = double(t.inner_time);
    if (last_inner_ < 0 || inner < last_inner_) last_inner_ = inner;
    if (playing_) media_time_ += (inner - last_inner_) * double(speed());
    last_inner_ = inner;
    if (media_time_ < 0) media_time_ = 0;

    int64_t want = int64_t(std::floor(media_time_ * info_.fps));
    if (want < 0) want = 0;
    if (!loop_ && total_frames_ > 0) want = std::min(want, total_frames_ - 1);
    return want;
}

void Video::sync(const TimeObject& t) {
#ifdef __EMSCRIPTEN__
    if (!hasTimeline()) return; // no camera in a page
    if (hasExtension(path_, {".gif"})) {
        if (!gif_) gif_ = std::make_shared<GifReader>(path_);
        wantedFrame(t); // moves media_time_
        finished_ = !loop_ && media_time_ >= info_.duration;
        if (const unsigned char* px = gif_->at(loop_ ? std::fmod(media_time_, info_.duration) : media_time_)) {
            glBindTexture(GL_TEXTURE_2D, tex_.texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, gif_->width, gif_->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        }
        return;
    }
    if (element_ < 0)
        element_ = slope_video_open(path_.c_str(), loop_);
    finished_ = slope_video_frame(element_, int(tex_.texture), playing_ && !ShowClock::paused(), double(speed()));
    return;
#endif
    const int64_t want = wantedFrame(t);
    // a live source is started from its first frame, there is nothing to seek to
    const int64_t start = hasTimeline() ? want : 0;

    // first draw or a dead stream, the cooldown spares a broken file one ffmpeg per frame
    if (!stream_) {
        if (finished_) return;
        if (!restart_now_ && !cooledDown()) return;
        seek(start);
        if (!stream_) return;
    }
    if (warm_) promoteWarmStream(want);
    if (want == shown_) return;

    if (hasTimeline()) {
        const double sp = double(speed());
        // the speed moved enough that the stream decodes the wrong share of frames
        if (stream_->stride != strideFor(sp) && cooledDown()) {
            seek(want);
            if (!stream_) return;
        }

        // where the clock is, told before draining so stale frames are dropped
        {
            std::lock_guard<std::mutex> lk(stream_->m);
            stream_->target = want;
        }
        stream_->room.notify_all();

        // seek on a jump only, five wall seconds so a fast playback is not one
        const int64_t jump = int64_t(5.0 * info_.fps * std::max(1.0, std::abs(sp)));
        // nothing before the stream's first frame can arrive, pending seek or not
        const bool unreachable = want < stream_base_;
        const bool wandered = !seek_pending_ && (want < shown_ || want > next_index_ + jump);
        if (cooledDown() && (unreachable || wandered)) {
            seek(want);
            if (!stream_) return;
        }
    }

    uploadWhenAvailable(want, Options::ExportMode);
}

// uploads the newest frame up to want, an export waits for it
void Video::uploadWhenAvailable(int64_t want, bool blocking) {
    auto s = stream_;
    std::vector<uint8_t> chosen;
    int64_t chosen_index = -1;
    int64_t produced = 0;
    bool at_eof = false;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (true) {
        {
            std::lock_guard<std::mutex> lk(s->m);
            while (!s->ready.empty() && s->ready.front().index <= want) {
                if (chosen_index >= 0) {
                    s->pool.push_back(std::move(chosen));
                    ++dropped_;
                }
                chosen_index = s->ready.front().index;
                chosen = std::move(s->ready.front().rgba);
                s->ready.pop_front();
            }
            queue_depth_ = int(s->ready.size());
            discarded_ = s->discarded;
            produced = s->produced;
            // ffmpeg can round one frame past the end
            const bool at_end = !loop_ && total_frames_ > 0 && want >= total_frames_ - 1;
            at_eof = s->eof && (s->ready.empty() || at_end);
            if (chosen_index >= 0 || at_eof) break;
        }
        s->room.notify_all();
        if (!blocking) break;
        if (std::chrono::steady_clock::now() > deadline) {
            spdlog::warn("[video] {} has no frame after 10 s, exporting the previous one", path_);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    if (chosen_index < 0) {
        if (at_eof) {
            if (loop_) {
                // ffmpeg left -stream_loop, restart at once unless it died young
                const bool worked = produced > int64_t(info_.fps);
                closeStream();
                restart_now_ = worked;
            }
            // the clip is over, hold the last frame and stop asking
            else
                finished_ = true;
            return;
        }
        ++starves_;
        s->room.notify_all();
        return;
    }

    glBindTexture(GL_TEXTURE_2D, tex_.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE,
                    chosen.data());
    ++uploaded_;
    seek_pending_ = false;
    shown_ = chosen_index;
    next_index_ = std::max(next_index_, chosen_index + 1);

    {
        std::lock_guard<std::mutex> lk(s->m);
        s->pool.push_back(std::move(chosen));
    }
    s->room.notify_all();
}

// read back from the texture, so it is the frame on screen
std::vector<unsigned char> Video::framePixels() const {
    if (!isValid() || shown_ < 0) return {};
    std::vector<unsigned char> px(size_t(w_) * size_t(h_) * 4);
    glBindTexture(GL_TEXTURE_2D, tex_.texture);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    return px;
}

bool Video::saveFrame(const std::string& file) const {
    auto px = framePixels();
    if (px.empty()) return false;

    // saveImage flips, GL framebuffers being bottom up, and this one is not
    const size_t row = size_t(w_) * 4;
    for (int y = 0; y < h_ / 2; ++y)
        std::swap_ranges(px.begin() + y * row, px.begin() + (y + 1) * row,
                         px.begin() + (h_ - 1 - y) * row);

    polyscope::saveImage(file, px.data(), w_, h_, 4);
    spdlog::info("[video] frame {} written to {}", shown_, file);
    return true;
}

void Video::display(const StateInSlide& sis) {
    anchor->updatePos(sis.getPosition());
    DisplayImage(tex_, sis, scale * sis.getScale());
}

// upright box, so a tilted clip is picked by its bounds
bool Video::rect(const StateInSlide& sis, ImVec2& pmin, ImVec2& pmax) const {
    if (!isValid()) return false;
    const Size s = Image::getScaledSize(tex_, scale * sis.getScale());
    const ImVec2 P = sis.getAbsolutePosition();
    pmin = ImVec2(float(P.x - s(0) * 0.5), float(P.y - s(1) * 0.5));
    pmax = ImVec2(float(pmin.x + s(0)), float(pmin.y + s(1)));
    return true;
}

void Video::handleClick(const StateInSlide& sis) {
    // nothing to pause on a live source, and an export has no mouse
    if (Options::ExportMode || !hasTimeline()) return;
    // the click that drops a primitive is not a click on what it lands on
    if (DragEditor::isPlacing()) {
        press_inside_ = false;
        return;
    }

    ImVec2 pmin, pmax;
    if (!rect(sis, pmin, pmax)) return;

    const ImGuiIO& io = ImGui::GetIO();
    // with a modifier the click is for the placement tools
    if (io.KeyCtrl || io.KeyShift || io.KeyAlt) {
        press_inside_ = false;
        return;
    }

    const ImVec2 m = io.MousePos;
    const bool over = m.x >= pmin.x && m.x <= pmax.x && m.y >= pmin.y && m.y <= pmax.y;

    if (ImGui::IsMouseClicked(0)) press_inside_ = over;
    if (ImGui::IsMouseReleased(0)) {
        // a drag on the clip is the camera being turned, not a click
        const ImVec2 d = ImGui::GetMouseDragDelta(0);
        if (press_inside_ && over && std::abs(d.x) + std::abs(d.y) < 4.f)
            togglePlay();
        press_inside_ = false;
    }
}

void Video::drawPlayOverlay(const StateInSlide& sis) const {
    ImVec2 pmin, pmax;
    if (!rect(sis, pmin, pmax)) return;

    const ImVec2 c((pmin.x + pmax.x) * 0.5f, (pmin.y + pmax.y) * 0.5f);
    const float r = std::min(pmax.x - pmin.x, pmax.y - pmin.y) * 0.12f;
    const float a = float(sis.getAlpha());

    auto* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(c, r, IM_COL32(0, 0, 0, int(120 * a)), 48);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.35f, c.y - r * 0.5f),
                          ImVec2(c.x - r * 0.35f, c.y + r * 0.5f),
                          ImVec2(c.x + r * 0.55f, c.y),
                          IM_COL32(255, 255, 255, int(230 * a)));
}

void Video::drawStats() const {
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "%dx%d  frame %lld  queue %d  uploaded %lld  dropped %lld/%lld  "
                  "starved %lld  seeks %lld",
                  w_, h_, (long long)shown_, queue_depth_, (long long)uploaded_,
                  (long long)dropped_, (long long)discarded_, (long long)starves_,
                  (long long)seeks_);
    ImGui::GetForegroundDrawList()->AddText(ImVec2(20, 20), IM_COL32(255, 220, 80, 255), buf);
}

// the on-screen overlay is invisible in a headless export run
void Video::logStats(const TimeObject& t) {
    ++steps_;
    if (t.from_begin - last_log_ < 2.0) return;
    // requests per second, tells a slow decoder from a slow app
    double draw_fps = double(steps_) / (t.from_begin - last_log_);
    last_log_ = t.from_begin;
    steps_ = 0;
    spdlog::info("[video] frame {} queue {} uploaded {} dropped {}/{} starved {} seeks {} "
                 "({:.0f} draws/s)",
                 shown_, queue_depth_, uploaded_, dropped_, discarded_, starves_, seeks_,
                 draw_fps);
}

} // namespace slope
