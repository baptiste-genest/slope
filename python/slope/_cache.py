import hashlib
import inspect
import os
import pickle

from ._slope import Options

# kept across hot reloads, which run the script again in the same process
_memory = {}


def _hash(data):
    return hashlib.sha256(data).hexdigest()[:12]


def _code(fn):
    try:
        return inspect.getsource(fn).encode()
    except (OSError, TypeError):
        return fn.__code__.co_code


def cached(name, fn, *args, **kwargs):
    """Returns fn(*args, **kwargs), saved in the project's slope_cache and computed again
    only when the code of fn or the arguments change. Functions fn calls are not watched."""
    if not Options.ProjectPath:
        raise RuntimeError("call deck.init(project_name, deck_file) before slope.cached()")
    if not name or any(c in name for c in '/\\:'):
        raise ValueError(f"slope.cached() needs a name usable as a file name, not {name!r}")
    code = _hash(_code(fn))
    key = f"{name}-{code}-{_hash(pickle.dumps((args, sorted(kwargs.items())), protocol=4))}"
    if key in _memory:
        return _memory[key]
    folder = os.path.join(Options.ProjectPath, "slope_cache", "python")
    file = os.path.join(folder, f"{key}.pkl")
    if os.path.exists(file):
        with open(file, "rb") as f:
            value = pickle.load(f)
    else:
        value = fn(*args, **kwargs)
        os.makedirs(folder, exist_ok=True)
        # results of an older version of fn
        for old in os.listdir(folder):
            parts = old[:-4].rsplit("-", 2)
            if old.endswith(".pkl") and len(parts) == 3 and parts[0] == name and parts[1] != code:
                os.remove(os.path.join(folder, old))
        with open(file + ".tmp", "wb") as f:
            pickle.dump(value, f, protocol=4)
        os.replace(file + ".tmp", file)
    _memory[key] = value
    return value
