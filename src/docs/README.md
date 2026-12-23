# Texts of the Documentation panel

The file editor reads these files when it opens, and reads them again when you save them.

`deck/*.yaml` has one entry per item of the deck:

```yaml
sun:
  value: what the item takes | names to suggest
  does: One or two short sentences.
  keys:
    softness: what it takes | default value | what it does | names to suggest
  example: |
    - sun: morning
```

- A key that takes nothing, such as `only_here`, has an empty first part.
- Quote a line that starts with `[` or `"`, or that contains `: ` or ` #`.
- `shader.yaml`, `snippet.yaml` and `python.yaml` are the panels of these files. The examples of `python.yaml` and `cpp.yaml` are also shown under `object`.
- In these panels, a section can have `about`, a text above its rows, and `example`, below them.
- Names to suggest are listed in `src/slides/deck/items/ProjectNames.h`.
- `test_deck_docs` checks that every key of the deck has a text, and that every example loads.

Write plain English, with short sentences and simple words. Say what a key does, not how it works.

An example shows the most useful keys in about 10 lines. It follows the advice that slope gives to authors.

- Place 2D items and 3D objects with a label, never with numbers. Give each one its own label.
- Move a 3D object with snippets.
- Use a name such as `palette/title` for a color, so the author edits it in the Tuner.
