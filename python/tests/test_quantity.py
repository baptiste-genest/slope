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
