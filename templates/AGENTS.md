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
- Timing follows keyframes named in the deck, never slide or frame numbers. See the next section.
- Only the computation itself stays compiled.

## Animate from keyframes

The author names a slide with `- keyframe: result`, and the code reads this name. The author can then add or move slides without any change in the code. These functions have the same names in C++, Python, snippets and shaders. In a shader, write them without `t.`.

- `t.sinceKeyframe("a")` goes from 0 to 1 during the slide change, about one second, and stays at 1. Use it first.
- `t.duringKeyframe("a")` is 1 on this slide and 0 on the others, with a smooth change. `t.duringKeyframe("a", "b")` is 1 from the slide `a` to the slide `b`.
- `t.secondsSinceKeyframe("a")` is the time since this slide, and 0 before it. Use it for an animation that has its own duration.
- `t.afterKeyframe("a")`, `t.beforeKeyframe("a")`, `t.atKeyframe("a")` and `t.slidesSinceKeyframe("a")` change at once.

All of them start at the same moment, when the author goes to the slide. No delay is needed between them.

Compute one value from these functions, with no test. It then changes smoothly on every slide:

```lua
--- height
-- one value for each slide
return 0.2 * t.duringKeyframe("low") + 1.5 * t.duringKeyframe("high")

--- opacity
-- appears and stays
return t.sinceKeyframe("result")

--- angle
-- a turn that takes 3 seconds
return math.pi * smoothstep(t.secondsSinceKeyframe("turn") / 3)
```

In a shader, give them to `mix`:

```glsl
vec3 color = mix(gray, viridis(value), sinceKeyframe("color"));
```

- Use a test such as `t.afterKeyframe("a")` only for something with no value in between, such as a number of steps, the choice of a texture or the start of a simulation. A test between two fixed values makes the image jump.
- Do not animate with `from_action`. It starts again at every slide change.
- A new object or text appears in the middle of the slide change, half a second after the keyframe starts.
- Check the change with `--shot 7@0,0.25,0.5,0.75,1`. Nothing must jump between two images.

## Light and shadows

- The shadows of the 3D scene come from the `sun:` of the deck, which belongs to the author. Never draw a fake shadow in a shader or with a dark mesh under an object.
- When a figure needs shadows, give the author the line `- sun: <name>`. A new name creates a sun that they edit in the Tuner. The next frames keep it, unless `only_here` is written under it.
- `darkness`, `softness` and `floor` are shared by all the suns, in the group `sun` of the Tuner. Do not suggest values for them in the deck, unless one slide needs its own.
- An object that floats needs a floor to receive its shadow. If the object moves, use a height, such as `floor: -0.6`. `floor: auto` is computed once, when the slide starts.
- A sun that moves during a slide is a snippet that returns a direction, used as `- sun: <snippet>`.
- Every mesh, point cloud, curve and vector casts a shadow, and a transparent object casts a lighter one. For a helper object that should not cast one, give the author the key `no_shadow`, written without a value under the object. In C++, use `NoShadow(mesh->at("label"))`.

## Several 3D views on a slide

- A viewport is a part of the slide with its own 3D view. The author owns it, like the rest of the deck. When a figure needs a comparison, a second point of view or a close-up, give the author the deck lines.
- `in: left` under a 3D object shows it in the viewport `left` only, and a new name creates the viewport. `in: [main, detail]` also shows it in the full scene, which is always called `main`.
- `- viewport: main` with `at: <label>` moves the full scene into a rectangle, to make room for another view. Without `at:`, it takes the whole slide again.
- The author moves a viewport with Ctrl + click, resizes it with B, and saves its camera by pressing C over it. Do not choose these values for them. The `.pos` file of its label has two more numbers, the width and the height as fractions of the slide.
- `- camera: compare` with `in: [before, after]` gives the same camera to two viewports. `follow: <point>` under a camera keeps a moving point at the center of the view.
- A text or an arrow can follow a point seen in a viewport, with `follow: detail.tip`, where `tip` is a 3D param or a snippet. For a vertex, use `follow: {object: bunny, vertex: 12, in: detail}`.
- An object has the same position, color and opacity in all its viewports. To show two versions of a mesh, register two objects.
- The deck can write `in:` under any object that you register. In the code, you only need `In(Viewport::Add("left"), mesh->at("label"))`, or `slope.In("left", mesh)` in Python, for the parts of a group.
- Shaders that read the 3D camera use the one of the full scene.

## Seeing the slides

- `slope_cache/live.json` says which slide the author's window shows (`slide`, `number`, `title`) and lists the reload errors. When the author says "this slide", it is that one. The file exists only while the window is open, and `pid` is its process.
- `<program> --project_path <project> --shot 7` draws slide 7 without a window into `slope_cache/shots/slide_7.png`, and writes `status.json` next to it with the errors and the title and number of every slide.
- `--shot 1,3,5`, `--shot 2-6` or `--shot all` draws each of these slides into its own image, and puts them side by side in `sheet.png`. `status.json` then lists them in `shots`.
- `--shot 7@0,0.5,1,2` draws slide 7 at these seconds after the slide change, side by side, to check an animation. It also shows the camera flights. The slide is still after `settled_after` seconds.
- `--shot_dir <folder>` writes the images and `status.json` in this folder, so two tries do not replace each other.
- `--shot` counts slides from 0, one per step. `number` is the one shown in the corner of the slide, the one the author uses. Both files list them side by side.
- To show you a precise moment of an animation, the author can press space, which pauses the animations, and then P, which takes a screenshot.
- Read the errors first, then look at the image, after every change.
- `slope_cache` is next to the program in C++, and next to the script in Python.

## Drafting a whole talk

When the author asks for a draft of the whole talk, composition included, first recommend that they compose it themselves. Slides structured and written by an agent are easy to recognize. If they still want the draft, you write `deck.yaml` and `views/` for it. Once you give the draft, these files belong to the author again.

- Everything above about placing and live editing applies to the deck too: every item `at:` a label, with its `.pos` file written, and no `at: [x, y]`.
- Keep the text short, as a starting point the author rewrites.
- For the next moment of a slide, use either `- step` in the same frame or a new frame with `same_title: true`. Neither is better in general. Decide case by case, and choose the one that makes the deck easier to write, read and change. A step is often easier when most of the slide stays, and a new frame when most of it changes.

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
