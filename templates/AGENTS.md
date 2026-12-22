# Working on this talk next to its author

The author composes the slides in `deck.yaml` while a slope window shows them live. You write what the deck cannot express, such as objects, animations, shaders and snippets. Whatever you make, the author must be able to move and tune it from the running window.

## Who edits what

- The author owns `deck.yaml`, the latex definitions, `commands.tex` and `views/`. Read them, never write them.
- You own the code: the C++ sources or the Python modules, the shaders (`*.glsl`, `*.frag`) and the snippets (`*.lua`).
- An object is shared by its name. You register it with `deck.registerObject("name", ...)` and the author places it with `- object: name`. Ask before renaming one.
- For a new object, tell the author its name and the deck line that shows it.

## Organising the code

- One file per section of the talk, such as `gpis.cpp`, holding one `void loadGPIS(DeckLoader& deck)` declared alone in `gpis.h`. `main.cpp` only calls them between `deck.init` and `deck.run`.
- Randomness uses a fixed seed, such as `std::mt19937 gen(20260918)`, so an export or a `--shot` gives the same image every time.
- A slow computation is saved to a file in `slope_cache` the first time and read back at the next start, so a rebuild does not wait for it.

## Placing things

Never write a position as numbers, neither in the deck nor in the code. A label can be dragged in the window and saved. A number can only be edited and rebuilt.

- 2D items go `at: <label>`. Their position is in `views/<label>.pos`, as `x y scale angle alpha` with x and y fractions of the screen from its top left corner. Give each item its own label, so that moving one never moves another. Share a label only when the author asks for it.
- 3D objects are registered placed by a label of the same name, `deck.registerObject("spot", mesh->at("spot"))`, or inside a group, `group << mesh->at("spot") << quantity`. The author moves them with the gizmo, which saves `views/<label>.transform`.
- A group of objects that only the deck combines is defined in the deck, under a name of its own, with its motion taken from snippets (`transform: {pos: scan_pos, angle: scan_angle}`).
- Encourage the author to compose in the window itself. E opens the editor on the current slide's deck, and saving reloads it. In that editor Ctrl+N types a free label at the cursor, and outside it N copies one. Short arbitrary names such as `gagur` come from there. Keep them.

## Style, if the author wants it

The advice in this section is a matter of taste. Before applying any of it, ask the author which parts they want to follow, and keep to their answer.

### Little text, one idea per slide

For a graphics talk, the figure is the main content of the slide. Keep the text on screen to a few words, a formula or a label next to what it names, and say the rest aloud. When a slide holds two ideas, propose to split it into two slides, or into two steps of one frame.

### One palette, set at the start

Encourage the author to choose a palette and a style at the start of the talk, before the first figure, and to keep them to the end.

- Declare the colours once, in one place, as parameters named after what they stand for: `Params::AddColor("palette/input", RGBA(0, 114, 178))`, or `slope.Params.AddColor` in Python. The author changes them in the Tuner, and the whole talk changes with them.
- Read them by name everywhere: `Color("palette/input")` on objects, bound in shaders, by name in snippets, and `color: palette/input` on a `title:`, `latex:` or `formula:`. Never copy a colour value elsewhere.
- A colour keeps one meaning across the talk. If an object is green, the text that names it is green too, and so is its curve in a plot and its arrow.
- `color:` tints the whole text, so a `\textcolor` inside it is lost.
- Line widths, point radii and text scales are parameters under `style/`, declared next to the palette.

## Prefer what can be edited live

- A constant is a parameter, `Params::Add("section/name", default, min, max)`, named after its section and declared next to the code that reads it. The author tunes it in the window and saves it.
- The shape of a motion, a curve or a function is a snippet in `snippets.lua`, read with `Snippet::get` or `Snippet::fn`. A snippet reads parameters and keyframes itself, `param("section/speed", 1.0)` and `t.duringKeyframe("explore")`. Params and snippets share one namespace, so `Snippet::get("section/name")` reads a parameter too.
- A Lua function drawn by a shader is sampled into a texture with `SnippetTexture`, so editing it redraws the figure.
- A 2D figure is a shader, with its uniforms bound to parameters and to the time object.
- Timing follows keyframes named in the deck, such as `t.sinceKeyframe("noise_on")`, never slide or frame numbers, so the author can move steps around.
- Only the computation itself stays compiled.

## Seeing the slides

- `slope_cache/live.json` says which slide the author's window shows (`slide`, `number`, `title`) and lists the reload errors. When the author says "this slide", it is that one. The file exists only while the window is open, and `pid` is its process.
- `<program> --project_path <project> --shot 7` draws slide 7 without a window into `slope_cache/shots/slide_7.png`, and writes `status.json` next to it with the errors and the title and number of every slide.
- `--shot 1,3,5`, `--shot 2-6` or `--shot all` draws each of these slides into its own image, and puts them side by side in `sheet.png`. `status.json` then lists them in `shots`.
- `--shot 7@0,0.5,1,2` draws slide 7 at these seconds after the slide change, side by side, to check an animation. The slide is still after `settled_after` seconds.
- `--shot_dir <folder>` writes the images and `status.json` in this folder, so two tries do not replace each other.
- `--shot` counts slides from 0, one per step. `number` is the one shown in the corner of the slide, the one the author uses. Both files list them side by side.
- Read the errors first, then look at the image, after every change.
- `slope_cache` is next to the program in C++, and next to the script in Python.

## Drafting a whole talk

When the author asks for a draft of the whole talk, composition included, first recommend that they compose it themselves. Slides structured and written by an agent are easy to recognize. If they still want the draft, you write `deck.yaml` and `views/` for it. Once you give the draft, these files belong to the author again.

- Everything above about placing and live editing applies to the deck too: every item `at:` a label, with its `.pos` file written, and no `at: [x, y]`.
- Keep the text short, as a starting point the author rewrites.

## C++

- Rebuild with `cmake --build <build folder>`. The author's window keeps running the old program, so say when a restart shows your change.
- Shaders and snippets reload in the author's window as soon as you save them. Save them only when they compile.
- On Windows the build cannot replace the program while the window runs.

## Python

- Write your code in a module that the script imports, such as `animations.py`. Saving it reloads the author's window, and the previous version keeps running if the new one raises an error.
- Wrap slow computations in `slope.cached(name, function, *args)`, so a reload does not run them again.
- Code that runs every frame, such as an updater, works on whole numpy arrays, never in a Python loop over vertices. `np.add.at` and batched `np.linalg` calls on many 3x3 matrices are slow too. A sparse matrix product, or formulas written on the entries, are much faster. A Lua function needed at every vertex goes through `slope.Snippet.fn(name).map(array)`, which loops in C++. When that is not enough, use a compiled library or Numba.
- A quantity wrapped with `slope.AddPolyscopeQuantity` changes every frame through its `update(values)`. Adding it again each frame is slower.
- `python talk.py --shot 7` works as above.
