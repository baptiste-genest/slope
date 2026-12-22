# The live window writes slope_cache/live.json, the slide shown and the reload errors.
import pytest

from conftest import needs_display

pytestmark = needs_display

SLIDES = '''
slides:
  - frame:
    - title: Shown
    - object: mesh
    - shader: broken.glsl
  - frame:
    - title: Next
'''


def test_live_status(deck):
    run = deck('''
    import os
    deck = slope.DeckLoader()
    deck.init("live", "deck.yaml")
    mesh = slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]])
    frames = [0]

    def tick(t):
        frames[0] += 1
        if frames[0] == 40:
            with open(os.path.join("slope_cache", "live.json")) as f:
                results["live"] = json.load(f)
            results["pid"] = os.getpid()
            finish(exit_now=True)

    mesh.updater = tick
    deck.registerObject("mesh", mesh)
    deck.run()
    ''', SLIDES, export=False, files={"broken.glsl": "void main() { fragColor = vec4(1, 0, 0 }\\n"}, timeout=60)
    assert run.returncode == 0, run.log
    live = run.results["live"]
    assert live["pid"] == run.results["pid"]
    assert (live["slide"], live["number"], live["title"], live["slide_count"]) == (0, 1, "Shown", 2)
    assert [s["title"] for s in live["slides"]] == ["Shown", "Next"]
    assert [e["file"].endswith("broken.glsl") for e in live["errors"]] == [True]


def test_removed_when_closed(deck):
    run = deck('''
    import os
    deck = slope.DeckLoader()
    deck.init("live", "deck.yaml")
    mesh = slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]])
    frames = [0]

    def tick(t):
        frames[0] += 1
        if frames[0] == 20:
            results["while_open"] = os.path.exists(os.path.join("slope_cache", "live.json"))
            slope.polyscope_bindings.unshow()

    mesh.updater = tick
    deck.registerObject("mesh", mesh)
    deck.run()
    results["after_close"] = os.path.exists(os.path.join("slope_cache", "live.json"))
    ''', SLIDES, export=False, files={"broken.glsl": "void main() {}\\n"}, timeout=60)
    assert run.returncode == 0, run.log
    assert run.results == {"while_open": True, "after_close": False}
