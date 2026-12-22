# What an installed slope needs at run time, and slope.cached.
import os
import subprocess
import sys

from conftest import needs_display


def python(code, **env):
    out = subprocess.run([sys.executable, "-c", code], env=dict(os.environ, **env),
                         capture_output=True, text=True, timeout=60)
    assert out.returncode == 0, out.stderr
    return out.stdout.strip()


def test_data_installed_with_the_module():
    found = python('''
import os, slope
root = os.path.dirname(slope.__file__)
print(sorted(f for f in os.listdir(os.path.join(root, "shaders")) if f.endswith(".glsl"))[:1],
      os.path.exists(os.path.join(root, "queries", "python.scm")))
''')
    assert found.startswith("['") and found.endswith("True"), found


def test_data_next_to_the_module_when_the_build_moved():
    found = python('''
import os, slope
root = os.path.dirname(slope.__file__)
slope.Options.ShaderPath = slope.Options.QueryPath = "/no/such/build/"
slope._slope._useDataDir(root)
print(slope.Options.ShaderPath == os.path.join(root, "shaders") + "/",
      slope.Options.QueryPath == os.path.join(root, "queries") + "/")
''')
    assert found == "True True"


def test_environment_wins():
    found = python('import slope; print(slope.Options.ShaderPath, slope.Options.QueryPath)',
                   SLOPE_SHADER_PATH="/my/shaders/", SLOPE_QUERY_PATH="/my/queries/")
    assert found == "/my/shaders/ /my/queries/"


@needs_display
def test_export_web_refused(deck):
    run = deck('''
    try:
        slope.DeckLoader().init("web", "deck.yaml", ["script.py", "--export_web"])
    except RuntimeError as e:
        results["error"] = str(e)
    ''')
    assert run.returncode == 0, run.log
    assert run.results["error"] == "--export_web works for C++ decks only, Python decks cannot be exported to the web yet"


CACHED = '''
deck = slope.DeckLoader()
deck.init("cache", "deck.yaml")
calls = []
def heavy(n):
    calls.append(n)
    return np.arange(n) * {factor}
results["first"] = slope.cached("heavy", heavy, 4).tolist()
results["again"] = slope.cached("heavy", heavy, 4).tolist()
results["other_args"] = slope.cached("heavy", heavy, 3).tolist()
results["calls"] = calls
'''


@needs_display
def test_cached(deck, tmp_path):
    first = deck(CACHED.format(factor=2))
    assert first.returncode == 0, first.log
    assert first.results == {"first": [0, 2, 4, 6], "again": [0, 2, 4, 6], "other_args": [0, 2, 4], "calls": [4, 3]}

    # a new process reads the file, as long as the code is the same
    second = deck(CACHED.format(factor=2))
    assert second.results["calls"] == []

    edited = deck(CACHED.format(factor=10))
    assert edited.results["first"] == [0, 10, 20, 30] and edited.results["calls"] == [4, 3]
    # the results of the previous code are removed
    assert len(os.listdir(tmp_path / "slope_cache" / "python")) == 2
