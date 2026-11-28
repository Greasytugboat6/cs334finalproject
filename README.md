# OBJ Phong Renderer

A small C++17/OpenGL 3.3 renderer that loads a Wavefront OBJ mesh and shades it
with a directional light using ambient, diffuse, and specular Phong terms.
Meshes are centered and uniformly scaled to fit the view. OBJ position and
normal indices may be positive or negative; polygon faces are triangulated.
When normals are absent, smooth normals are generated from adjacent faces.
Texture coordinates and material files are currently ignored.
The `Obj` class in `src/obj.hpp` and `src/obj.cpp` owns each loaded mesh's
vertices and indexed triangles; UV coordinates are not stored.
Its `polygons()` method returns exterior boundary points and a normal for each
edge-connected, consistently oriented coplanar triangle group.
Coplanar groups with holes are returned as their source triangles so every
returned polygon has a single, hole-free boundary.
Each result is a `Polygon` class instance declared in `src/polygon.hpp`, with
read-only accessors for its exterior points, normal, and triangle count.
`Polygon::splitVoronoi(regionCount)` deterministically generates sites from the
polygon's vertex positions and clips a simple polygon, including concave
polygons, into Voronoi regions.

## Requirements

- CMake 3.16 or newer
- A C++17 compiler
- OpenGL development libraries
- GLFW 3.3 or newer

On Debian/Ubuntu, install the dependencies with:

```sh
sudo apt install build-essential cmake libgl1-mesa-dev libglfw3-dev
```

## Build and run

```sh
cmake -S . -B build
cmake --build build
./build/obj_phong config.toml
```

The configuration file must define `base_model` as a string filepath and
`model_scale` as a positive scale applied to the loaded model's coordinates, and
`face_count` as the number of largest model polygons to generate layouts for.
`voronoi_density` scales the default Voronoi region budget:

```toml
base_model = "assets/cube.obj"
model_scale = 1.0
face_count = 6
voronoi_density = 1.0

[layout]
object_range = 5.0
prism_range = 10.0
attempts_per_area = 25.0
min_footprint_size = 0.02
max_footprint_size = 0.6
min_height = 0.02
max_height = 0.56
rotation_mode = "individual"
```

Relative model paths are resolved relative to the configuration file. Copy
`config.toml` and update `base_model` to load a different OBJ model. The model
is centered and normalized by the OBJ loader before `model_scale` is applied to
its coordinates. Values above `1.0` enlarge the model and values below `1.0`
shrink it. The model polygons are sorted by descending area; `face_count` must not exceed the number
of detected polygons and may be zero to disable layouts.
The default region budget is the model's triangle count, distributed by polygon
area. `voronoi_density = 2.0` doubles that budget, while `0.5` halves it; values
below the minimum needed to assign one region per polygon are clamped to that
minimum.

The `[layout]` section controls box placement. `attempts_per_area` is multiplied
by each polygon's area to determine the placement attempts per box-size step.
`object_range` and `prism_range` control camera-distance LOD in model/world
units, measured in 3D from each Voronoi region's center. Full layouts, including
configured OBJ objects, are generated within `object_range`; rectangular
prisms only are generated between `object_range` and `prism_range`. Layouts are
unloaded when the camera moves beyond `prism_range`, and `object_range` must
not exceed `prism_range`. Generation runs asynchronously, one dedicated thread
per region layout, with at most eight layout threads running concurrently;
OpenGL upload and unloading remain on the main thread.
When a region upgrades from prism-only to full detail, it reuses its existing
prism placements as the object-placement starting point and keeps the current
GPU layout visible until the upgraded mesh is ready, avoiding a blank flicker
while objects are generated.
`min_footprint_size` and `max_footprint_size` bound both footprint dimensions
(width and depth) in model units; `min_height` and `max_height` separately bound
box height. `rotation_mode` accepts `"individual"` (random angle per box),
`"quarter_turn"` (independent random 90-degree increments from
`rotation_degrees`), `"layout"` (one random angle shared by boxes on each
polygon), or `"constant"`. `quarter_turn` and `constant` require
`rotation_degrees`, specified in degrees.

Add one `[[layout.objects]]` table per additional OBJ type. Its `path` is
resolved relative to the config file. The OBJ is normalized by the loader, then
a scale is sampled from its configured range for each placement attempt.
`weight` controls how often that object type is selected relative to the other
entries. Each object can use `individual`, `quarter_turn`, `layout`, or
`constant` rotation. `quarter_turn` independently selects a rotation offset of
0, 90, 180, or 270 degrees from `[layout].rotation_degrees`; `constant` uses
that angle without an offset.

```toml
[[layout.objects]]
path = "assets/example.obj"
weight = 2.0
min_scale = 0.1
max_scale = 0.25
rotation_mode = "layout"
```

Additional objects are attempted after the generated rectangular prisms and
share the layout's polygon containment and overlap checks.

Use **W/A/S/D** to move horizontally, **Shift/Ctrl** to move up/down, and the
**arrow keys** to look around. Press Escape to close the window. Movement speed
is frame-rate independent. The light direction and material color are defined
in `shaders/fragment.glsl`. The vertex and fragment shaders are copied into the
build directory by CMake and loaded from `shaders/` at runtime.
Press **V** to toggle the deterministic, uniquely colored Voronoi split view.
The requested region budget is distributed across detected polygons in
proportion to their area. The split view uses flat colors without Phong lighting.

## Model sources
Container: https://free3d.com/3d-model/container-169022.html?dd_referrer=https%3A%2F%2Ffree3d.com%2F3d-models%2Fobj 
Washing machine: https://free3d.com/3d-model/bosch-washing-machine-62754.html
Square Turss: https://free3d.com/3d-model/square-truss-straight-segment-21-38754.html

