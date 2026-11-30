# Procedural Kitbasher

A C++17/OpenGL 3.3 procedural kitbasher that loads a Wavefront OBJ mesh,
generates Voronoi-based layouts, and places configurable objects and prisms on
selected model polygons. Materials use configurable ambient, diffuse, and
specular Phong shading. Meshes are centered and uniformly scaled to fit the
view. OBJ position and normal indices may be positive or negative; polygon
faces are triangulated. When normals are absent, smooth normals are generated
from adjacent faces. Texture coordinates and material files are currently
ignored.
The renderer uses a 4096-pixel directional shadow map when supported by the
graphics device. Bilinear percentage-closer filtering compares four nearby
depth texels and interpolates their visibility, with an additional weighted
3-by-3 filter for softer edges. It also uses depth-based screen-space ambient
occlusion to add contact shadows and local shading around geometry.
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
- GLM
- JPEG development libraries

On Debian/Ubuntu, install the dependencies with:

```sh
sudo apt install build-essential cmake libgl1-mesa-dev libglfw3-dev libglm-dev libjpeg-dev
```

On Fedora, install the development packages (the JPEG runtime package alone
does not include the headers or linker file required to build):

```sh
sudo dnf install gcc-c++ cmake mesa-libGL-devel glfw-devel glm-devel libjpeg-turbo-devel
```

## Build and run

```sh
./run.sh
```

The script configures and builds the project, then runs it with `config.toml`.
To use a different configuration file, pass its path to the script:

```sh
./run.sh path/to/config.toml
```

Paths in the configuration file are resolved relative to that file. Runtime
assets and shaders are loaded from the project directory.

The configuration file must define `base_model` as a string filepath,
`base_material` as an index into the material list, and `model_scale` as a
positive scale applied to the loaded model's coordinates, and
`face_count` as the number of largest model polygons to generate layouts for.
`voronoi_density` scales the default Voronoi region budget:

```toml
base_model = "assets/cube.obj"
model_scale = 1.0
face_count = 6
voronoi_density = 1.0
base_material = 0

[[materials]]
color = "#FFFFFF"
ambient = 0.16
diffuse = 0.78
specular = 0.35
shininess = 32.0

[[materials]]
color = "#B87845"
ambient = 0.16
diffuse = 0.78
specular = 0.35
shininess = 32.0

[layout]
object_range = 5.0
prism_range = 10.0
attempts_per_area = 25.0
min_footprint_size = 0.02
max_footprint_size = 0.6
min_height = 0.02
max_height = 0.56
rotation_mode = "individual"
prism_material_indices = [1, 0]
prism_material_weights = [0.8, 0.2]
```

Define each material as a `[[materials]]` table. `color` uses `#RRGGBB`;
`ambient`, `diffuse`, and `specular` are Phong coefficients, while `shininess`
is the Phong exponent. Indices are zero-based. The base model uses the single
`base_material` index. Rectangular prisms use the weighted choices in
`[layout]`; each `[[layout.objects]]` table has its own `material_indices` and
matching `material_weights` arrays. For example:

```toml
material_indices = [0, 1]
material_weights = [0.25, 0.75]
```

Each generated prism or object placement independently samples its material
from the corresponding weighted list. Indices and weights must have matching
lengths, and weights must be non-negative with at least one positive value.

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
while objects are generated. Object placement attempts that overlap a prism
may place the object on that prism instead, but only when the full rotated
footprint fits inside the prism's top face and does not overlap another object
at that height.

An optional `[layout.boundary_object]` section places repeated OBJ segments on
Voronoi cell edges before prisms and other configured objects in full-detail
layouts. Prism-only LOD reserves their edge footprints without meshing them.
The OBJ is
aligned along its longest horizontal (`x` or `z`) axis. Its `min_scale` and
`max_scale` select the base scale for each edge; `stretch_to_fit = true`
adjusts the length scale so an even number of copies exactly spans that edge.
When false, copies keep their selected scale and the largest whole number that
fits is evenly spaced along the edge. `include_external` enables placement on
edges along the source polygon boundary; internal edges are assigned to only
one adjoining cell using the positive local-y direction, or positive local-x
for exactly horizontal edges. Every edge selects one material from its
weighted lists, shared by all copies on that edge. For example:

```toml
[layout.boundary_object]
path = "assets/30-21-SquareTrussStraightSegment-21-OBJ/SquareTrussStraightSegment_21_Obj.obj"
min_scale = 0.1
max_scale = 0.2
stretch_to_fit = true
include_external = true
material_indices = [1, 2]
material_weights = [0.3, 0.7]
```

An optional `[layout.vertex_object]` section places one OBJ at every Voronoi
region vertex in full-detail layouts. Shared vertices are assigned to a single
layout so adjacent regions do not duplicate the placement. Objects are not
checked for collisions with other placements. `include_external` controls
vertices whose two adjoining edges both lie on the source polygon boundary.
`min_scale` and `max_scale` choose a uniform scale per placement, and
`material_indices` with `material_weights` select the material. Vertex objects
on external edges are inset by half the configured boundary object's transverse
width, when a boundary object is configured.
support `rotation_mode = "independent"` (or `"individual"`) for a random angle,
`"quarter_turn"` for an independent random 90-degree increment from
`rotation_degrees`, and `"constant"` for a fixed angle. The latter two require
`rotation_degrees`:

```toml
[layout.vertex_object]
path = "assets/example.obj"
min_scale = 0.1
max_scale = 0.2
include_external = true
rotation_mode = "quarter_turn"
rotation_degrees = 45.0
material_indices = [1, 2]
material_weights = [0.3, 0.7]
```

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
in `shaders/fragment.glsl`.
The skybox uses `assets/background.jpg`, expected to be a 3-by-4 cubemap
cross with square faces: +Y above the three side faces, -Y below +Z, and -Z
at the bottom. Each face is oriented while loading to match OpenGL's cubemap
face coordinate convention.
Press **V** to toggle the deterministic, uniquely colored Voronoi split view.
The requested region budget is distributed across detected polygons in
proportion to their area. The split view uses flat colors without Phong lighting.

## Model sources
Spaceships: https://mehrasaur.itch.io/3d-spaceships-pack
Container: https://free3d.com/3d-model/container-169022.html?dd_referrer=https%3A%2F%2Ffree3d.com%2F3d-models%2Fobj 
Washing machine: https://free3d.com/3d-model/bosch-washing-machine-62754.html
Square Turss: https://free3d.com/3d-model/square-truss-straight-segment-21-38754.html
Street Lamp: https://free3d.com/3d-model/street-lamp-419100.html
Stage Light: https://free3d.com/3d-model/stage-light-11-507175.html
Turrets: https://t-allen-studios.itch.io/turret-pack-01
Castle Tower: https://free3d.com/3d-model/castle-tower-1-801796.html 
Castelo Wall: https://free3d.com/3d-model/castle-wall-688719.html
Village House: https://free3d.com/3d-model/village-house-905585.html
Windmill: https://free3d.com/3d-model/low-poly-stylized-windmill-740781.html
Background: https://www.pinterest.com/psp12101/skybox_cubemap/