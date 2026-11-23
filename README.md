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
./build/obj_phong                   # opens the included cube
./build/obj_phong path/to/model.obj
```

Use **W/A/S/D** to move horizontally, **Shift/Ctrl** to move up/down, and the
**arrow keys** to look around. Press Escape to close the window. Movement speed
is frame-rate independent. The light direction and material color are defined
in `shaders/fragment.glsl`. The vertex and fragment shaders are copied into the
build directory by CMake and loaded from `shaders/` at runtime.
Press **V** to toggle the deterministic, uniquely colored Voronoi split view.
The requested region budget is distributed across detected polygons in
proportion to their area, with the original model triangle count as the total
budget. The split view uses flat colors without Phong lighting.
# cs334finalproject
