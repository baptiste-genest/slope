# A conda Python loads its own libstdc++, which can be older than the one the
# system OpenGL driver needs. The window then fails to open. This uses the newer one.
import ctypes
import glob
import os
import sys
import sysconfig


def _version(path):
    # libstdc++.so.6.0.29 gives (6, 0, 29)
    tail = os.path.realpath(path).split(".so.")[-1]
    try:
        return tuple(int(x) for x in tail.split("."))
    except ValueError:
        return ()


def _system_lib():
    arch = sysconfig.get_config_var("MULTIARCH") or ""
    for d in [f"/usr/lib/{arch}", "/usr/lib64", "/usr/lib", *glob.glob("/usr/lib/*-linux-gnu")]:
        p = os.path.join(d, "libstdc++.so.6")
        if os.path.exists(p):
            return p
    return None


def _loaded():
    try:
        with open("/proc/self/maps") as f:
            for line in f:
                if "libstdc++.so" in line:
                    return line.split()[-1]
    except OSError:
        pass
    return None


def fix():
    if not sys.platform.startswith("linux") or os.environ.get("SLOPE_KEEP_LIBSTDCXX"):
        return
    system = _system_lib()
    own = os.path.join(sys.base_prefix, "lib", "libstdc++.so.6")
    if not system or not os.path.exists(own) or _version(own) >= _version(system):
        return
    loaded = _loaded()
    if loaded is None:
        # nothing loaded a libstdc++ yet, so every later load reuses this one
        ctypes.CDLL(system, mode=ctypes.RTLD_GLOBAL)
        return
    if _version(loaded) >= _version(system):
        return
    script = sys.argv[0] if sys.argv else ""
    if script.endswith(".py") and os.path.exists(script) and not os.environ.get("SLOPE_LIBSTDCXX_RESTARTED"):
        # numpy or another module already loaded the old one, which cannot be replaced
        env = dict(os.environ, SLOPE_LIBSTDCXX_RESTARTED="1")
        env["LD_PRELOAD"] = ":".join(filter(None, [system, env.get("LD_PRELOAD")]))
        sys.stdout.flush()
        sys.stderr.flush()
        os.execve(sys.executable, [sys.executable] + sys.orig_argv[1:], env)
    print(f"[slope] this Python uses an old libstdc++ ({loaded}), so the window may fail to open. "
          f"Import slope before numpy, or run with LD_PRELOAD={system}", file=sys.stderr)
