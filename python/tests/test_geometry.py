# Geometry from numpy arrays of any dtype or nested lists, and the errors of bad input.
from conftest import needs_display

pytestmark = needs_display


def test_geometry_inputs(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("geometry", "deck.yaml")

    def attempt(name, f):
        try:
            f()
            results[name] = "ok"
        except Exception as e:
            results[name] = type(e).__name__

    quad = [[0, 0, 0], [1, 0, 0], [0, 1, 0], [1, 1, 0]]
    m = slope.Mesh.Add(quad, [[0, 1, 2], [1, 3, 2]])
    results["lists_vertices"] = m.getVertices().tolist()
    results["lists_faces"] = m.getFaces().tolist()

    m32 = slope.Mesh.Add(np.array(quad, np.float32), np.array([[0, 1, 2], [1, 3, 2]], np.int32))
    results["f32_vertices"] = m32.getVertices().tolist()

    attempt("mixed_polygons", lambda: slope.Mesh.Add(quad + [[2, 0, 0]], [[0, 1, 3, 2], [1, 4, 3]]))
    attempt("fortran_order", lambda: slope.Mesh.Add(np.asfortranarray(np.array(quad, float)), [[0, 1, 2]]))
    attempt("two_columns", lambda: slope.Mesh.Add([[0, 0], [1, 0], [0, 1]], [[0, 1, 2]]))
    attempt("index_out_of_range", lambda: slope.Mesh.Add(quad, [[0, 1, 9]]))
    attempt("update_list", lambda: m.updateMesh([[0, 0, 1], [1, 0, 1], [0, 1, 1], [1, 1, 1]]))
    attempt("update_wrong_count", lambda: m.updateMesh([[0, 0, 1]]))
    results["updated_z"] = m.getVertices()[:, 2].tolist()

    attempt("cloud_list", lambda: slope.PointCloud.Add([[0, 0, 0], [1, 1, 1]]))
    attempt("network_lists", lambda: slope.CurveNetwork.Add([[0, 0, 0], [1, 0, 0], [1, 1, 0]], [[0, 1], [1, 2]]))
    attempt("curve_list", lambda: slope.Curve3D.Add([[0, 0, 0], [1, 0, 0]]))
    attempt("curve_function", lambda: slope.Curve3D.Add(lambda s: (s, 0, 0)))
    attempt("vectors_lists", lambda: slope.VectorField.Add([[0, 0, 0]], [[0, 0, 1]], 1.0))
    ''')
    assert run.returncode == 0, run.log
    r = run.results
    quad = [[0, 0, 0], [1, 0, 0], [0, 1, 0], [1, 1, 0]]
    assert r["lists_vertices"] == quad
    assert r["lists_faces"] == [[0, 1, 2], [1, 3, 2]]
    assert r["f32_vertices"] == quad
    assert r["mixed_polygons"] == "ok"
    assert r["fortran_order"] == "ok"
    assert r["two_columns"] == "TypeError"
    assert r["index_out_of_range"] == "RuntimeError"
    assert r["update_list"] == "ok"
    assert r["update_wrong_count"] == "ValueError"
    assert r["updated_z"] == [1, 1, 1, 1]
    for name in ["cloud_list", "network_lists", "curve_list", "curve_function", "vectors_lists"]:
        assert r[name] == "ok", name
