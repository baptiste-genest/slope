# Uniforms from numpy and the orientation of readback, checked on rendered pixels.
from conftest import needs_display

pytestmark = needs_display


def test_uniforms_and_readback(deck):
    run = deck('''
    deck = slope.DeckLoader()
    deck.init("shader", "deck.yaml")

    fx = slope.Shader.Add("""
    uniform vec3 c;
    uniform float w[3];
    void main() {
        vec2 uv = gl_FragCoord.xy / iResolution.xy;
        fragColor = vec4(c.r, w[1], uv.y, 1.);
    }""", 64, 32)
    fx.set("c", np.array([0.25, 0.5, 0.75]))  # a vector, as getCurrentPos() gives it
    fx.setArray("w", np.array([0.1, 0.6, 0.9]))  # a float[3], whatever its length

    def look(t):
        img = fx.readback()
        if img is not None:
            results["shape"] = list(img.shape)
            results["top"] = img[0, 32].tolist()
            results["bottom"] = img[-1, 32].tolist()
            results["pixel_y0"] = list(fx.readbackPixel(32, 0))

    fx.updater = look
    deck.registerObject("fx", fx)
    deck.run()
    ''', '''
    slides:
      - frame:
        - object: fx
          at: CENTER
    ''')
    assert run.returncode == 0, run.log
    r = run.results
    assert r["shape"] == [32, 64, 4]
    top, bottom = r["top"], r["bottom"]
    assert abs(top[0] - 0.25) < 0.01 and abs(top[1] - 0.6) < 0.01
    # top row first, as in an image
    assert top[2] > 0.95 and bottom[2] < 0.05
    # readbackPixel keeps GL's y, from the bottom
    assert r["pixel_y0"][2] < 0.05
