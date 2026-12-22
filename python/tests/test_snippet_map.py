# SnippetFn.map calls a snippet function once per row of numpy arrays, the loop in C++.
from conftest import needs_display

pytestmark = needs_display

SNIPPETS = '''\
--- affine
return function(x, a) return a * x + 1 end

--- pair
return function(x, y) return x + y, x * y end
'''

# the snippets are loaded when the deck runs, so the calls go in an updater
YAML = """\
snippets: snippets.lua
slides:
  - frame:
      - object: probe
"""


def test_map(deck):
    r = deck('''
        deck = slope.DeckLoader()
        deck.init("t", "deck.yaml")

        def check(t):
            if results:
                return
            affine = slope.Snippet.fn("affine")
            x = np.linspace(-1, 1, 1000)
            y = affine.map(x, 3.0)
            results["shape"] = list(y.shape)
            results["same"] = bool(np.allclose(y, [affine(v, 3.0) for v in x]))
            results["exact"] = bool(np.allclose(y, 3 * x + 1))
            # any dtype, and a 2D input of one column
            results["int"] = affine.map(np.arange(4), 2.0).tolist()
            results["column"] = list(affine.map(x[:, None].astype(np.float32), 1.0).shape)
            pair = slope.Snippet.fn("pair", 2)
            p = pair.map(x, x[::-1])
            results["pair_shape"] = list(p.shape)
            results["pair"] = bool(np.allclose(p, np.column_stack([x + x[::-1], x * x[::-1]])))
            for name, call in [("rows", lambda: pair.map(x, x[:10])), ("none", lambda: affine.map(1.0, 2.0))]:
                try:
                    call()
                    results[name] = "no error"
                except ValueError as e:
                    results[name] = str(e)

        probe = slope.Point.Add([0.0, 0.0, 0.0])
        probe.updater = check
        deck.registerObject("probe", probe)
        deck.run()
    ''', YAML, files={"snippets.lua": SNIPPETS})
    assert r.returncode == 0, r.log
    res = r.results
    assert res["shape"] == [1000]
    assert res["same"] and res["exact"]
    assert res["int"] == [1.0, 3.0, 5.0, 7.0]
    assert res["column"] == [1000]
    assert res["pair_shape"] == [1000, 2] and res["pair"]
    assert "1000 and 10 rows" in res["rows"]
    assert "at least one numpy array" in res["none"]
