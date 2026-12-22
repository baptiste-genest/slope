# A wrapped polyscope quantity survives polyscope replacing it, and its structure being removed.
from conftest import needs_display

pytestmark = needs_display

SLIDES = '''
slides:
  - frame:
    - object: mesh
    - object: field
  - frame:
    - object: mesh
    - object: field
'''


def test_quantity_replaced_by_name(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("quantity", "deck.yaml")

    mesh = slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]])
    first = mesh.pc.add_vertex_scalar_quantity("f", np.zeros(3))
    field = slope.AddPolyscopeQuantity(first)

    def readd(t):
        # polyscope deletes the quantity it replaces, which the slides still show
        mesh.pc.add_vertex_scalar_quantity("f", np.full(3, float(t.absolute_frame_number)))

    mesh.updater = readd
    deck.registerObject("mesh", mesh)
    deck.registerObject("field", field)
    deck.run()
    results["found"] = field.q is not None
    ''', SLIDES)
    assert run.returncode == 0, run.log
    assert run.results["found"] is True


def test_quantity_of_removed_structure(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("quantity", "deck.yaml")

    mesh = slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]])
    field = slope.AddPolyscopeQuantity(mesh.pc.add_vertex_scalar_quantity("f", np.zeros(3)))
    name = mesh.getPolyscopeName()

    # removed without slope knowing, while the field is on the slides
    def remove(t):
        if slope.polyscope_bindings.has_surface_mesh(name):
            slope.polyscope_bindings.remove_surface_mesh(name, True)

    remover = slope.Point.Add((0, 0, 0))
    remover.updater = remove
    deck.registerObject("remover", remover)
    deck.registerObject("field", field)
    deck.run()
    results["q"] = field.q is None
    ''', SLIDES.replace("object: mesh", "object: remover"))
    assert run.returncode == 0, run.log
    assert run.results["q"] is True


def test_quantity_update(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("quantity", "deck.yaml")

    mesh = slope.Mesh.Add([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]])
    pc = mesh.pc
    field = slope.AddPolyscopeQuantity(pc.add_vertex_scalar_quantity("f", np.zeros(3)))
    colors = slope.AddPolyscopeQuantity(pc.add_vertex_color_quantity("c", np.zeros((3, 3), np.float32)))
    arrows = slope.AddPolyscopeQuantity(pc.add_vertex_vector_quantity("v", np.zeros((3, 3), np.float32), slope.polyscope_bindings.VectorType.standard))

    def check(t):
        if results:
            return
        field.update([1, 2, 3])
        colors.update(np.eye(3))
        arrows.update(np.ones((3, 3)))
        buf = pc.get_quantity_buffer_Float("f", "values")
        results["values"] = buf.get_value(2)
        for name, call in [("shape", lambda: field.update(np.zeros(4))), ("columns", lambda: colors.update(np.zeros(3)))]:
            try:
                call()
                results[name] = "no error"
            except ValueError as e:
                results[name] = str(e)

    mesh.updater = check
    deck.registerObject("mesh", mesh)
    deck.registerObject("field", field)
    deck.run()
    ''', SLIDES)
    assert run.returncode == 0, run.log
    res = run.results
    assert res["values"] == 3.0
    assert "(3)" in res["shape"]
    assert "(3, 3)" in res["columns"]


def test_snippet_read_too_early(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("quantity", "deck.yaml")
    slope.Snippet.fn("wave")(1.0)
    ''', "snippets: snippets.lua\nslides: []\n", files={"snippets.lua": "--- wave\nreturn function(x) return x end\n"}, export=False, args=[])
    assert "call it from an updater" in run.log
