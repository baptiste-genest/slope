import os as _os

from ._slope import *
from ._slope import polyscope_bindings, _useDataDir
from ._cache import cached

_useDataDir(_os.path.dirname(_os.path.abspath(__file__)))
