# --shot draws one slide, or instants of it, into slope_cache/shots with a status.json.
import json
import struct

from conftest import needs_display

pytestmark = needs_display

SLIDES = '''
slides:
  - frame:
    - title: First
  - frame:
    - title: Second
    - object: mesh
    - shader: broken.glsl
'''

SCRIPT = '''
deck = slope.DeckLoader()
deck.init("shot", "deck.yaml")
deck.registerObject("mesh", slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]]))
deck.run()
'''

FILES = {"broken.glsl": "void main() { fragColor = vec4(1, 0, 0 }\n"}


def png_size(path):
    with open(path, "rb") as f:
        return struct.unpack(">II", f.read(24)[16:24])


def shoot(deck, tmp_path, spec):
    run = deck(SCRIPT, SLIDES, files=FILES, args=["--shot", spec, "--resolution", "320x180"])
    status = tmp_path / "slope_cache" / "shots" / "status.json"
    return run, json.loads(status.read_text()) if status.exists() else None


def test_settled_slide(deck, tmp_path):
    run, status = shoot(deck, tmp_path, "1")
    assert run.returncode == 0, run.log
    assert status["slide"] == 1 and status["slide_count"] == 2 and status["title"] == "Second"
    assert [s["number"] for s in status["slides"]] == [1, 2]
    assert png_size(status["image"]) == (320, 180)
    assert [e["file"].endswith("broken.glsl") for e in status["errors"]] == [True]
    # a live window of the same project keeps its own ImGui and polyscope settings
    assert not (tmp_path / "imgui.ini").exists() and not (tmp_path / ".polyscope.ini").exists()


def test_instants(deck, tmp_path):
    run, status = shoot(deck, tmp_path, "1@1.5,0,0.5")
    assert run.returncode == 0, run.log
    assert status["times"] == [0, 0.5, 1.5] and status["settled_after"] == 1
    assert png_size(status["image"]) == (3 * 160, 90)


def test_missing_slide(deck, tmp_path):
    run, status = shoot(deck, tmp_path, "5")
    assert run.returncode == 1
    assert status["slide_count"] == 2 and "image" not in status
