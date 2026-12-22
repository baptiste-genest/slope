# Python functions called by the deck, in both forms, and one that fails without stopping the slides.
from conftest import needs_display

pytestmark = needs_display

ONE_SLIDE = '''
slides:
  - frame:
    - object: still
    - object: timed
    - object: failing
'''


def test_functions_with_or_without_time(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("callbacks", "deck.yaml")

    still = slope.Point.Add(lambda: (1, 2, 3))
    timed = slope.Point.Add(lambda t: (t.absolute_frame_number * 0 + 4, 5, 6))
    failing = slope.Point.Add((0, 0, 0))
    calls = {"failing": 0}

    def explode(t):
        calls["failing"] += 1
        raise RuntimeError("on purpose")

    failing.updater = explode
    for name, p in [("still", still), ("timed", timed), ("failing", failing)]:
        deck.registerObject(name, p)
    deck.run()
    results["still"] = still.getCurrentPos().tolist()
    results["timed"] = timed.getCurrentPos().tolist()
    results["failing_calls"] = calls["failing"]
    ''', ONE_SLIDE)
    assert run.returncode == 0, run.log
    assert run.results["still"] == [1, 2, 3]
    assert run.results["timed"] == [4, 5, 6]
    # turned off after its first failure, and the deck goes on
    assert run.results["failing_calls"] == 1
    assert "on purpose" in run.log
