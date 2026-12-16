# Ray Tracer (Project 3A)

A ray tracer for spheres in C++ for CSCI 5607 Project 3A. It reads the course scene format and has every feature on the 3A list: CSG with spheres, point, directional and spot lights with shadows, reflection, refraction, three kinds of supersampling, motion blur, depth of field, and a live OpenGL window. Project 3B (triangles, a BVH, textures and more) continues in [FullRayTracer](https://github.com/maryamkameli/FullRayTracer).

<p align="center">
  <img src="renders/glass.png" width="720">
</p>

## Compile

```
g++ -O2 -std=c++17 rayTrace_vec3.cpp -o raytracer -pthread
```

With the live window (SDL3 + OpenGL):

```
# macOS (Homebrew SDL3)
g++ -O2 -std=c++17 -DUSE_SDL rayTrace_vec3.cpp glad/glad.c -o raytracer -pthread \
    -I/opt/homebrew/include -L/opt/homebrew/lib -lSDL3
# Linux
g++ -O2 -std=c++17 -DUSE_SDL rayTrace_vec3.cpp glad/glad.c -o raytracer -pthread $(pkg-config --cflags --libs sdl3)
```

## Run

```
./raytracer [scenefile.txt] [--threads n]
```

It prints the progress every 10%, then the render time and the average samples per pixel, and writes a PNG (or a BMP if the output name ends in `.bmp`).

## Features

| 3A feature | Where to see it |
|---|---|
| Camera placement, film resolution, aspect ratio | every scene |
| Background color | `scenes/glass.txt` |
| User interface with OpenGL output | live window, below |
| PNG or BMP output | `output_image: name.bmp` |
| Spheres | every scene |
| CSG difference and intersection of spheres | `scenes/csg.txt` |
| Ambient light | `ambient_sphere.txt` |
| Point lights, shadows, multiple lights | `scenes/lights.txt` |
| Directional lights | `scenes/lights.txt`, `scenes/glass.txt` |
| Spot lights | `scenes/lights.txt`, `spot_sphere.txt` |
| Basic sampling, jittered and adaptive supersampling | `scenes/sampling.txt` |
| Motion blur | `scenes/motion.txt` |
| Depth of field | `scenes/dof.txt` |
| Phong color and specularity | every scene |
| Reflection and refraction | `scenes/glass.txt` |

## Renders

**Refraction and reflection.** The glass ball (index of refraction 1.5) shows the red and green balls behind it upside down, and the mirror ball reflects the whole scene. Fresnel adds more reflection on the glass toward its edges.

**CSG.** The red sphere has a smaller sphere subtracted from it (difference), and the blue lens is the part two spheres share (intersection). The gold ball is a plain sphere for comparison.

<p align="center">
  <img src="renders/csg.png" width="720">
</p>

**Multiple lights.** A red, a green and a blue point light make colored shadows where one light is blocked and the other two still reach. A spot light makes the bright pool around the white ball on the left, and a dim directional light fills in the rest.

<p align="center">
  <img src="renders/lights.png" width="720">
</p>

**Motion blur.** The red ball slides sideways and the blue one moves up while the shutter is open. The gold ball stays still.

<p align="center">
  <img src="renders/motion.png" width="720">
</p>

**Depth of field.** A lens of radius 0.18 focused on the green ball, 10.5 units away. The red ball in front and the two in the back are out of focus.

<p align="center">
  <img src="renders/dof.png" width="720">
</p>

**Live window.** Built with `-DUSE_SDL`, the program opens a window and shows the image as the rows come in, drawn with OpenGL as a texture. The title shows the percent done and then the render time.

<p align="center">
  <img src="renders/ui_progress.png" width="560">
</p>

**Course scenes.**

<p align="center">
  <img src="spheres1.png" width="400"> <img src="spheres2.png" width="400">
</p>
<p align="center">
  <img src="bear.png" width="400"> <img src="spot.png" width="300">
</p>

## Sampling

`sampling: uniform n` shoots an n x n grid of rays through each pixel. `jittered n` puts each of those rays at a random spot in its own cell, which turns the stair steps on edges into fine noise. `adaptive n t` starts with 4 jittered rays and only shoots the full n x n where those 4 disagree by more than t in any color channel, so the extra rays go to edges and not to flat areas.

The aliasing test scene has thin, far away spheres and hard edges. Times are the best of three runs at 640x360 with 2 threads on a 2-core Linux machine. PSNR is measured against a 256 samples per pixel render.

| Sampling | Samples per pixel | Time | PSNR |
|---|---|---|---|
| uniform 1 (one ray per pixel) | 1 | 39 ms | 37.2 dB |
| uniform 2 x 2 | 4 | 137 ms | 45.5 dB |
| jittered 2 x 2 | 4 | 151 ms | 43.4 dB |
| adaptive 4, threshold 0.1 | 4.2 | 142 ms | 47.0 dB |
| uniform 4 x 4 | 16 | 450 ms | 53.1 dB |
| jittered 4 x 4 | 16 | 467 ms | 52.4 dB |

Adaptive sampling costs about the same as 4 rays per pixel and looks better than either 2 x 2 option, at a third of the time of 4 x 4. It can still miss a sphere that is smaller than the gaps between its first 4 rays, which is why it doesn't reach the 4 x 4 quality.

<p align="center">
  <img src="renders/sampling_compare.png" width="720">
</p>

## Scene File Format

The course format (see `SceneFile.pdf`), plus a few commands for the extra features.

```
# Camera Setup
camera_pos: <x> <y> <z>
camera_fwd: <x> <y> <z>
camera_up: <x> <y> <z>
camera_fov_ha: <half_angle>
camera_aperture: <lens_radius> <focus_distance>     # depth of field (new)

# Image Parameters
film_resolution: <width> <height>
output_image: <filename.png or filename.bmp>
sampling: <uniform|jittered|adaptive> <n> [threshold]  # n x n rays per pixel (new)

# Materials
material: <ar> <ag> <ab> <dr> <dg> <db> <sr> <sg> <sb> <ns> <tr> <tg> <tb> <ior>
#   ambient, diffuse and specular colors, Phong exponent, transmissive color, index of refraction
#   the specular color also sets how much the surface reflects

# Objects
sphere: <cx> <cy> <cz> <radius>
sphere_motion: <cx> <cy> <cz> <radius> <dx> <dy> <dz>  # moves by (dx,dy,dz) during the exposure (new)
csg_difference: <ax> <ay> <az> <ar> <bx> <by> <bz> <br>    # sphere a minus sphere b (new)
csg_intersection: <ax> <ay> <az> <ar> <bx> <by> <bz> <br>  # the part inside both (new)

# Lights
ambient_light: <r> <g> <b>
point_light: <r> <g> <b> <x> <y> <z>
directional_light: <r> <g> <b> <dx> <dy> <dz>
spot_light: <r> <g> <b> <px> <py> <pz> <dx> <dy> <dz> <angle1> <angle2>

# Scene Parameters
background: <r> <g> <b>
max_depth: <recursion_depth>
```

## Implementation Details

**Ray-Sphere Intersection.** I used the quadratic formula to find where a ray hits a sphere. If there are multiple hits, I use the closest one in front of the camera.

**Phong Shading.** I used the Phong lighting model, which combines ambient, diffuse, and specular light to make the objects look more realistic. Point and spot lights fall off with the distance squared. Spot lights are at full strength inside angle1 and fade to nothing at angle2.

**Shadows.** For each light, I send a shadow ray. If it hits something before the light, that point is in shadow.

**Reflection.** Reflections are done by sending a new ray in the reflection direction, R = I - 2(N · I)N, weighted by the specular color. A reflected ray that hits nothing picks up the background color.

**Refraction.** I used Snell's law to bend light through transparent objects and mixed reflection and refraction using Schlick's approximation of the Fresnel equations. When the ray is inside the object the indices swap, and when Snell's law has no answer the light is totally reflected.

**CSG.** For each sphere the ray gets an entry and an exit distance. For an intersection the solid is where both ranges overlap. For a difference, the range of the second sphere is cut out of the range of the first, and the surfaces that come from the second sphere get flipped normals, since they face into the hole. The hit is the first boundary in front of the ray, which also works for rays that start inside the solid.

**Motion blur.** Every camera ray gets a random time between 0 and 1, and a moving sphere's center is `center + time * motion` for that ray and all the shadow, reflection and refraction rays that come from it.

**Depth of field.** Each camera ray starts from a random point on a lens disk and goes through the point where the pinhole ray would cross the focus plane, so only things at the focus distance stay sharp.

**Threads.** Rows are handed out one at a time to as many threads as the computer has, so faster rows don't leave threads waiting.

## Limitations

At first, I started with the PGA code from Homework 3, but later I switched to vec3 since it was easier to use. Everything is still a sphere or a two-sphere CSG shape, there is no acceleration structure, and every ray tests every object. That is fine for these scenes, but it is what Project 3B (FullRayTracer) adds a BVH for. The CSG shapes can't move, only plain spheres can.
