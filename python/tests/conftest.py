# Each test writes a small Python deck, runs it in its own process and reads what it reported.
import json
import os
import subprocess
import sys
import textwrap

import pytest

# a script reports through `results`, written when it ends or calls finish()
PRELUDE = '''\
import json, os, sys
import numpy as np
import slope
results = {}
def finish(exit_now=False):
    with open(os.environ["SLOPE_TEST_OUT"], "w") as f:
        json.dump(results, f)
    if exit_now:
        sys.stdout.flush()
        os._exit(0)
'''

needs_display = pytest.mark.window


def pytest_addoption(parser):
    parser.addoption("--headless", action="store_true", help="skip the tests that open a window, for machines without OpenGL 3")


def pytest_configure(config):
    config.addinivalue_line("markers", "window: the test opens a window")


def pytest_collection_modifyitems(config, items):
    no_screen = sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY"))
    if not (no_screen or config.getoption("--headless")):
        return
    skip = pytest.mark.skip(reason="slope opens a window")
    for item in items:
        if "window" in item.keywords:
            item.add_marker(skip)


class Run:
    def __init__(self, proc, results, log):
        self.returncode = proc.returncode
        self.results = results
        self.log = log


@pytest.fixture
def deck(tmp_path):
    """deck(script, yaml, export=True, files={}, args=None) runs the script in tmp_path, args replacing --export."""

    def run(script, yaml="slides: []\n", export=True, files=None, timeout=120, args=None):
        (tmp_path / "deck.yaml").write_text(textwrap.dedent(yaml))
        for name, text in (files or {}).items():
            (tmp_path / name).write_text(textwrap.dedent(text))
        (tmp_path / "script.py").write_text(PRELUDE + textwrap.dedent(script) + "\nfinish()\n")
        out = tmp_path / "results.json"
        env = dict(os.environ, SLOPE_TEST_OUT=str(out))
        # a live deck runs in a hidden window, so the tests open nothing on screen
        cmd = [sys.executable, "script.py", "--hidden_window"] + (args if args is not None else ["--export"] if export else [])
        # the log goes to a file, kept when the run hangs
        log = tmp_path / "log.txt"
        with open(log, "w") as f:
            try:
                proc = subprocess.run(cmd, cwd=tmp_path, env=env, stdout=f, stderr=subprocess.STDOUT, timeout=timeout)
            except subprocess.TimeoutExpired:
                pytest.fail(f"timed out after {timeout} s, log in {log}")
        results = json.loads(out.read_text()) if out.exists() else None
        return Run(proc, results, log.read_text())

    return run
