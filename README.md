# What is Slope?
## [Documentation Website](https://slopedoc.github.io/), [Code Examples](https://github.com/baptiste-genest/SlopeExamples), [Project Template](https://github.com/baptiste-genest/SlopeTemplate) & [Tutorial video](https://youtu.be/YEEsuHSZFN0)
Exporting scientific results or complicated concepts into pretty presentations is a very hard process that very often leads to a sad succession of screenshots and equations.


But talking about graphics and geometry without 3D is both a waste of joy and clarity.

Hence we propose **Slope**, a 3D slide engine based on [Polyscope](https://polyscope.run/), which you can add to your scientific code!

The goal is to allow researchers, teachers and geometry lovers to easily illustrate concepts with *pretty & interactive* 3D slides and animations.
<p align="center">
  <img src="https://slopedoc.github.io/static/slope.gif" alt="Slope">
</p>

### Main features:

- :fire: **Python bindings** :fire: `pip install slope-slides`, and even the animations are hot-reloaded, see [the Python page](https://slopedoc.github.io/deck/python/)
- Easy integration of all polyscope primitives and quantities
- LaTeX compilation, with hot-reloading
- Slides written in a YAML deck, which you can edit while the talk runs
- :fire: **In-App text editor & documentation!** :fire:
- :fire: **Live shaders, synchronizable with polyscope!** :fire:
- :fire: **Animation logic in hot-reloaded Lua snippets** :fire:, and values that you can change during the talk
- Full control over objects and animations
- Automatic transitions
- Shadows in the 3D scene, with `- sun: morning` in the deck. The direction and the look of the sun are edited during the talk
- Multi-view compositing
- Step by step code display
- Plots drawn live: curves, scatters and log axes, from a file, a formula or your own data
- Interactivity with ImGui widgets
- Forced pauses to control the pace of the talk, and a rehearsal mode
- Text and items that follow a point of the 3D scene

### Python

```
pip install slope-slides
```

The deck is the same YAML file, and a Python script registers its objects. When you save the script, slope reloads it during the talk, with nothing to compile.

```python
import numpy as np
import slope

deck = slope.DeckLoader()
deck.init("my_talk", "deck.yaml")

bunny = slope.Mesh.Add("bunny.obj")
V = bunny.getVertices()

def animate(t):
    a = t.duringKeyframe("flatten")
    bunny.updateMesh(V * [1, 1 - 0.8 * a, 1])

bunny.updater = animate
deck.registerObject("bunny", bunny)
deck.run()
```

Run it with `python talk.py`. LaTeX, ImageMagick, Ghostscript and ffmpeg are needed as for C++, see below. More details on the [Python page](https://slopedoc.github.io/deck/python/) and in the `*_python` [examples](https://github.com/baptiste-genest/SlopeExamples).

### Presentations with *Slope*:

Here is a [YouTube playlist](https://youtube.com/playlist?list=PLmC_RrzoO5-dHpV4h-ZX7077p0G-bjQWw&si=YfHUrDVlMtzPaDGn) of presentations made with Slope. Please let me know if you want to add your presentation to the list!

### Install dependencies

#### Linux
```
sudo apt-get update
sudo apt-get install -y build-essential cmake git xorg-dev libglu1-mesa-dev libgl1-mesa-dev libegl-dev libgl1-mesa-dri imagemagick ghostscript texlive-latex-base texlive-latex-extra texlive-latex-recommended texlive-fonts-recommended ffmpeg
```
Then build:
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

#### Windows
Install Visual Studio 2022 (C++ workload), [MiKTeX](https://miktex.org/), then with [scoop](https://scoop.sh/):
```
scoop install git imagemagick ghostscript ffmpeg
```
Build from a *Developer PowerShell for VS 2022* in a new terminal:
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```
The webcam is not available on Windows yet.

Slope looks for LaTeX, ImageMagick, Ghostscript and ffmpeg when it starts, so you can install or move them after the build. If slope does not find one of them, give its path with `SLOPE_PDFLATEX`, `SLOPE_MAGICK`, `SLOPE_GHOSTSCRIPT`, `SLOPE_FFMPEG` or `SLOPE_FFPROBE`.
