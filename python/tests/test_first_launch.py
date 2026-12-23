# python -m slope opens the deck of the current folder, without a script.
import json
import subprocess
import sys

from conftest import needs_display


def launch(folder, *args):
    return subprocess.run([sys.executable, "-m", "slope", *args], cwd=folder, capture_output=True, text=True, timeout=120)


@needs_display
def test_deck_of_the_folder(tmp_path):
    (tmp_path / "deck.yaml").write_text("slides:\n  - frame:\n    - title: First\n")
    run = launch(tmp_path, "--shot", "0", "--resolution", "320x180")
    assert run.returncode == 0, run.stdout + run.stderr
    # the cache is in the project, not in the folder of the package
    status = json.loads((tmp_path / "slope_cache" / "shots" / "status.json").read_text())
    assert status["title"] == "First"


@needs_display
def test_no_deck(tmp_path):
    run = launch(tmp_path, "--shot", "0")
    assert run.returncode == 1
    assert "There is no deck file" in run.stderr
