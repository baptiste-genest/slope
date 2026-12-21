# The module, its stubs and its import order, none of which needs a window.
import ast
import os
import subprocess
import sys
from pathlib import Path

import pytest
import slope


def test_bindings_reachable_as_polyscope_expects():
    assert sys.modules["polyscope_bindings"] is slope.polyscope_bindings
    assert sys.modules["polyscope_bindings.imgui"] is slope.polyscope_bindings.imgui
    assert sys.modules["polyscope_bindings.implot"] is slope.polyscope_bindings.implot


def test_no_python_keyword_as_name():
    assert slope.Params.Visible.None_ is not None


def test_stubs_installed_and_valid():
    root = Path(slope.__file__).parent
    assert (root / "py.typed").exists()
    stubs = list((root / "_slope").rglob("*.pyi"))
    assert stubs
    for stub in stubs:
        ast.parse(stub.read_text(), str(stub))


def test_polyscope_imported_first_is_refused():
    code = "import sys, types; sys.modules['polyscope_bindings'] = types.ModuleType('polyscope_bindings'); import slope"
    proc = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True)
    assert proc.returncode != 0
    assert "import slope before polyscope" in proc.stderr


def test_official_polyscope_uses_slope_bindings():
    pytest.importorskip("polyscope", reason="the polyscope package is not installed")
    import polyscope.core

    assert polyscope.core.psb is slope.polyscope_bindings
