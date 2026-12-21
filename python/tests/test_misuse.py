# Calls in the wrong order say what to call instead.
from conftest import needs_display

pytestmark = needs_display


def test_wrong_order(deck):
    run = deck('''
    def message(f):
        try:
            f()
        except Exception as e:
            return f"{type(e).__name__}: {e}"

    results["3d_before_init"] = message(lambda: slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]]))
    results["run_before_init"] = message(lambda: slope.DeckLoader().run())
    deck = slope.DeckLoader()
    deck.init("misuse", "deck.yaml")
    results["init_twice"] = message(lambda: deck.init("misuse", "deck.yaml"))
    ''')
    assert run.returncode == 0, run.log
    r = run.results
    assert r["3d_before_init"] == "RuntimeError: call deck.init(project_name, deck_file) before making 3D objects"
    assert r["run_before_init"] == "RuntimeError: call deck.init(project_name, deck_file) before deck.run()"
    assert r["init_twice"] == "RuntimeError: deck.init() was already called"
