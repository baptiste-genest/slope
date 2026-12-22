# color: on latex, formula and title tints the text, a palette name following its parameter.
import json
import struct
import zlib

from conftest import needs_display

pytestmark = needs_display

SLIDES = '''
slides:
  - frame:
    - title: Tinted
      color: palette/geometry
      at: [0.5, 0.15]
    - formula: \\rule{3cm}{1cm}
      color: palette/geometry
      at: [0.5, 0.6]
'''


def pixels(path):
    # 8 bit RGB or RGBA, the PNGs slope writes
    data = open(path, "rb").read()
    w, h, depth, ctype = struct.unpack(">IIBB", data[16:26])
    assert depth == 8 and ctype in (2, 6)
    n = 3 if ctype == 2 else 4
    idat, i = b"", 8
    while i < len(data):
        size, kind = struct.unpack(">I4s", data[i:i + 8])
        if kind == b"IDAT":
            idat += data[i + 8:i + 8 + size]
        i += 12 + size
    raw, stride, rows, prev = zlib.decompress(idat), w * n, [], bytearray(w * n)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - n] if x >= n else 0
            b, c = prev[x], prev[x - n] if x >= n else 0
            p = a + b - c
            pred = [0, a, b, (a + b) // 2, a if abs(p - a) <= min(abs(p - b), abs(p - c)) else b if abs(p - b) <= abs(p - c) else c][f]
            line[x] = (line[x] + pred) & 255
        rows.append([tuple(line[x * n:x * n + 3]) for x in range(w)])
        prev = line
    return rows


def test_palette_tints_text(deck, tmp_path):
    run = deck('''
    slope.Params.AddColor("palette/geometry", [0.1, 0.7, 0.2, 1])
    deck = slope.DeckLoader()
    deck.init("color", "deck.yaml")
    deck.run()
    ''', SLIDES, args=["--shot", "0", "--resolution", "320x180"])
    assert run.returncode == 0, run.log
    status = json.loads((tmp_path / "slope_cache" / "shots" / "status.json").read_text())
    assert status["errors"] == []
    rows = pixels(status["image"])
    # the rule is solid, the palette colour itself
    green = [p for row in rows[60:] for p in row if abs(p[0] - 26) < 12 and abs(p[1] - 178) < 12 and abs(p[2] - 51) < 12]
    assert len(green) > 1000
    title = [p for row in rows[:50] for p in row if sum(p) < 600]
    assert title and all(p[1] >= p[0] and p[1] >= p[2] for p in title)
