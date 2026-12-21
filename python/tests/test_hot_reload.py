# Live hot reload of an edited module and a broken one, and the memory of old runs.
import sys

import pytest
from conftest import needs_display

pytestmark = [needs_display, pytest.mark.skipif(not sys.platform.startswith("linux"), reason="reads /proc for memory")]

# Each run of the script is a generation, whose updater takes the next step once the window is up.
SCRIPT = '''
import gc, time
from pathlib import Path
import helper

here = Path(__file__).parent
gen_file = here / "gen.txt"
gen = int(gen_file.read_text()) + 1 if gen_file.exists() else 1
gen_file.write_text(str(gen))

def rss_mb():
    gc.collect()
    for line in open("/proc/self/status"):
        if line.startswith("VmRSS"):
            return int(line.split()[1]) / 1024

log_file = here / "log.json"
log = json.loads(log_file.read_text()) if log_file.exists() else []
log.append({"gen": gen, "value": helper.VALUE, "rss": rss_mb()})
log_file.write_text(json.dumps(log))

deck = slope.DeckLoader()
deck.init("hot", "deck.yaml")

# heavy enough that a generation kept alive shows in the memory
N = 300_000
blob = slope.Mesh.Add(np.random.rand(N, 3), np.arange(N).reshape(-1, 3))
start = time.time()
done = set()

def once(name, after):
    if name in done or time.time() - start < after:
        return False
    done.add(name)
    return True

def step(t):
    if gen == 1 and once("edit", 0.5):
        (here / "helper.py").write_text("VALUE = 2\\n")
    elif gen == 2:
        if once("break", 0.5):
            (here / "helper.py").write_text("VALUE = (\\n")
        # still running here because the broken reload kept this generation
        elif once("repair", 2.0):
            # through a file, the next generation having its own `results`
            state = {"kept_after_error": True, "log_before_repair": json.loads(log_file.read_text())}
            (here / "state.json").write_text(json.dumps(state))
            (here / "helper.py").write_text("VALUE = 3\\n")
    elif 3 <= gen < 11 and once("touch", 0.3):
        Path(__file__).touch()
    elif gen == 11 and once("end", 0.3):
        results.update(log=json.loads(log_file.read_text()), **json.loads((here / "state.json").read_text()))
        finish(exit_now=True)

if gen == 2:
    (here / "state.json").write_text(json.dumps({"kept_after_error": False, "log_before_repair": []}))

blob.updater = step
deck.registerObject("blob", blob)
deck.run()
'''


def test_reload(deck, tmp_path):
    run = deck(SCRIPT, "slides:\n  - frame:\n    - object: blob\n", export=False,
               files={"helper.py": "VALUE = 1\n"}, timeout=60)
    assert run.results is not None, run.log
    r = run.results
    values = [g["value"] for g in r["log"]]
    # the edit is seen, the broken module adds no generation, the repair is seen
    assert values[:3] == [1, 2, 3], values
    assert r["kept_after_error"] is True
    assert [g["gen"] for g in r["log_before_repair"]] == [1, 2]
    assert "error at helper.py:1" in run.log

    # freed two reloads later, so the memory stays flat from generation 5 on
    rss = [g["rss"] for g in r["log"]]
    growth = (rss[-1] - rss[4]) / (len(rss) - 5)
    print("rss per generation", [round(x) for x in rss], "growth per reload", round(growth, 1))
    # a kept generation leaves at least slope's copy of the vertices, polyscope freeing its own buffers
    vertices_mb = 300_000 * 3 * 8 / 2**20
    assert growth < vertices_mb / 2, rss
