import os as _os
from importlib.metadata import PackageNotFoundError as _NotFound, version as _version

from ._libstdcxx import fix as _fix_libstdcxx

_fix_libstdcxx()

from ._slope import *
from ._slope import polyscope_bindings, _useDataDir
from ._cache import cached

_useDataDir(_os.path.dirname(_os.path.abspath(__file__)))

try:
    __version__ = _version("slope-slides")
except _NotFound:  # imported from a build folder, not installed
    __version__ = "unknown"
