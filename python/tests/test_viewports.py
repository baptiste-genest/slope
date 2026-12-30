# Python objects in several viewports, placed by the deck or by slope.In.
import json

import pytest
from conftest import needs_display
from test_text_color import pixels

pytestmark = needs_display

VIEWPORTS = '''
    - viewport: left
      at: [0.25, 0.5]
      resolution: [900, 900]
    - viewport: right
      at: [0.75, 0.5]
      resolution: [900, 900]
'''

RED, BLUE = "[0.9, 0.05, 0.05, 1]", "[0.05, 0.05, 0.9, 1]"


def picture(deck, tmp_path, body, slides):
    run = deck(f'''
deck = slope.DeckLoader()
deck.init("viewports", "deck.yaml")
def ball(position, color, radius=0.4):
    p = slope.Point.Add(position, radius)
    p.setColor(slope.Color(*color))
    return p
{body}
deck.run()
''', "slides:\n  - frame:\n" + slides + VIEWPORTS, args=["--shot", "0", "--resolution", "320x180"])
    assert run.returncode == 0, run.log
    status = json.loads((tmp_path / "slope_cache" / "shots" / "status.json").read_text())
    assert status["errors"] == [], run.log
    rows = pixels(status["image"])
    return lambda x, y: rows[int(y * 180)][int(x * 320)]


def is_red(c):
    return c[0] > 1.5 * max(c[1], c[2])


def is_blue(c):
    return c[2] > 1.5 * max(c[0], c[1])


def test_in_of_the_deck(deck, tmp_path):
    at = picture(deck, tmp_path, f'''
deck.registerObject("a", ball([0, 0, 0], {RED}))
deck.registerObject("b", ball([5, 0, 0], {BLUE}))
''', '''
    - object: a
      in: left
    - object: b
      in: [right]
''')
    assert is_red(at(0.25, 0.5)) and is_blue(at(0.75, 0.5))


def test_parts_of_a_group(deck, tmp_path):
    at = picture(deck, tmp_path, f'''
g = slope.PrimitiveGroup()
g << slope.In("left", ball([0, 0, 0], {RED})) << slope.In(["right"], ball([5, 0, 0], {BLUE}).at(1))
deck.registerObject("both", g)
''', '''
    - object: both
''')
    assert is_red(at(0.25, 0.5)) and is_blue(at(0.75, 0.5))


@pytest.mark.parametrize("target", ["{object: b, vertex: 0}", "spot"])
def test_camera_follows_a_moving_point(deck, tmp_path, target):
    at = picture(deck, tmp_path, f'''
deck.registerObject("a", ball([0, 0, 0], {RED}))
deck.registerObject("b", ball(lambda t: [6, 2, 1], {BLUE}, 0.2))
slope.Snippet.derive("spot", lambda t: [6, 2, 1])
''', f'''
    - object: a
      in: [left, right]
    - object: b
      in: [left, right]
    - camera: right
      in: right
      follow: {target}
''')
    assert is_blue(at(0.75, 0.5))


def test_position_in_a_viewport(deck, tmp_path):
    at = picture(deck, tmp_path, f'''
deck.registerObject("b", ball([5, 2, 1], {BLUE}, 0.2))
mark = slope.Shader.Add("void main() {{ fragColor = vec4(1., 0., 0., 1.); }}", 60, 60)
deck.registerObject("mark", mark)
deck.registerPlacer("on_ball", lambda: slope.WorldToScreen([5, 2, 1], "right") if slope.WorldToScreen([5, 2, 1], "right") is not None else [0, 0])
assert slope.WorldToScreen([5, 2, 1], "nowhere") is None
''', '''
    - object: b
      in: [left, right]
    - camera: right
      in: right
      follow: {object: b, vertex: 0}
    - object: mark
      follow: on_ball
''')
    assert is_red(at(0.75, 0.5)) and is_blue(at(0.25, 0.5))


def test_unknown_viewport_is_an_error(deck):
    run = deck('''
deck = slope.DeckLoader()
deck.init("viewports", "deck.yaml")
deck.registerObject("b", slope.Point.Add([0, 0, 0]))
deck.registerObject("mark", slope.Shader.Add("void main() { fragColor = vec4(1.); }", 8, 8))
deck.registerPlacer("wrong", lambda: slope.WorldToScreen([0, 0, 0], "lefft") or [0, 0])
deck.run()
''', "slides:\n  - frame:\n    - object: b\n      in: left\n    - object: mark\n      follow: wrong\n", args=["--shot", "0", "--resolution", "320x180"])
    assert run.returncode == 0, run.log
    assert run.log.count('no viewport is called "lefft"') == 1, run.log


def test_in_refuses_2d_items_and_empty_lists(deck):
    run = deck('''
deck = slope.DeckLoader()
deck.init("viewports", "deck.yaml")
for names, item in (([], slope.Point.Add([0, 0, 0])), ("left", slope.Shader.Add("void main() { fragColor = vec4(1.); }", 8, 8).at(0.5, 0.5))):
    try:
        slope.In(names, item)
    except Exception as e:
        results.setdefault("errors", []).append(str(e))
finish(exit_now=True)
''')
    assert run.results is not None, run.log
    assert len(run.results["errors"]) == 2, run.results
    assert "name of a viewport" in run.results["errors"][0]


# the script is saved 5 times, and the objects of each run replace the ones of the last run
RELOAD = '''
import time
from pathlib import Path
here = Path(__file__).parent
gen_file = here / "gen.txt"
gen = int(gen_file.read_text()) + 1 if gen_file.exists() else 1
gen_file.write_text(str(gen))
deck = slope.DeckLoader()
deck.init("hot", "deck.yaml")
a, b = slope.Point.Add([0, 0, 0], 0.4), slope.Point.Add(lambda t: [5, 0, 0], 0.4)
g = slope.PrimitiveGroup()
g << slope.In("left", a) << slope.In("right", b)
start = time.time()
def step(t):
    if time.time() - start < 0.4 or results:
        return
    if gen < 6:
        results["touched"] = True
        Path(__file__).touch()
    else:
        results.update(gen=gen)
        finish(exit_now=True)
a.updater = step
deck.registerObject("both", g)
deck.run()
'''


def test_reload(deck):
    run = deck(RELOAD, "slides:\n  - frame:\n    - object: both" + VIEWPORTS + '''
    - camera: right
      in: right
      follow: {object: both, vertex: 0}
''', export=False, timeout=60)
    assert run.results == {"gen": 6}, run.log
    assert "rror" not in run.log, run.log
