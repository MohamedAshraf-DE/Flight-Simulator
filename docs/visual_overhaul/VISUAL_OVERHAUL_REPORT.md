# Flight Simulator – Visual Overhaul Report

All screenshots in this folder were rendered by the actual build (`x64\Release\flightsim.exe`) at 1920×1080
unless stated otherwise. Test machine: Windows 11, NVIDIA GeForce RTX 3060 Laptop GPU (driver 621.14),
OpenGL 4.3 core profile.

## 1. Before / after

| | Before (original code) | After |
|---|---|---|
| Default start (3000 m, heading east) | `before_default_1080p.png` (`before_default_640x480.png` = original default 640×480 window, with its ImGui panel) | `after_default_chase.png` |
| Orbit camera, full throttle | – | `after_orbit_afterburner.png` |
| Mountains (south) | – | `after_mountains.png` |
| Low sun (7°) | – | `after_low_sun.png` |
| Above the cloud layer (6500 m) | – | `after_above_clouds.png` |
| Low altitude (≈900 m) | – | `after_low_altitude.png` |
| 1280×720 window (HUD scaling) | – | `after_1280x720_hud_scaling.png` |
| Live keyboard input (K + D held) | – | `after_live_input_roll_throttle.png` |

## 2. Visual improvements

**Sky and atmosphere**
- Physically based single-scattering sky (Rayleigh + Mie) rendered into a small HDR cubemap. It is re-rendered only when
  the sun moves or the altitude changes by more than 250 m. The sky deepens with altitude and turns warm at low sun.
- The same cubemap supplies the haze colour, the ambient light for terrain and aircraft, and the reflections. Sky,
  fog and lighting always agree.
- Sun disc with limb darkening. Sun colour comes from the atmospheric transmittance along the sun ray, so it is
  white at noon and orange at sunset.
- Height-dependent aerial perspective (exponential fog with wavelength-dependent extinction), which gives distant
  mountains a natural blue fade instead of a uniform grey fog.
- Procedural cloud layer at 4800 m (tileable fBm noise): self-shadowing toward the sun, silver lining (Henyey-Greenstein
  phase function), powder term, wind drift, and cloud shadows on the ground. Coverage is adjustable (C key, `--clouds`).
  The layer is visible from above and below.

**Terrain**
- Heights are decoded at full precision from the terrarium-encoded heightmap into a float texture. The original used
  8-bit greyscale heights, which caused terracing.
- Bicubic B-spline height filtering when magnified, so slopes are smooth instead of faceted. Normals, ambient occlusion
  and a water mask are precomputed on the CPU.
- Soft terrain self-shadowing from the sun (CPU ray-march over the heightmap, multithreaded, recomputed when the sun
  moves) and cascaded detail: macro colour variation, forest canopy, rock on steep slopes, snow on high peaks, and
  detail normals that fade with on-screen size to avoid aliasing.
- High-pass detail transfer from the higher-resolution zoom-11 satellite tile wherever it covers the map (NW quarter).
- Water: Fresnel reflection of the sky and clouds, GGX sun glint, animated ripples that fade with their on-screen size
  (no tiling lattice), and a depth tint.
- Anti-tiling noise (two rotated, non-commensurate lookups), mirrored repeat at the map edges, sRGB textures and
  anisotropic filtering.

**Aircraft**
- Cook-Torrance GGX specular + Lambert diffuse with image-based ambient from the sky cubemap, reflections of the sky
  above the horizon and of the ground below it, and specular occlusion.
- Per-part materials: painted airframe, glass canopy (Fresnel reflective, alpha blended in a second pass), darker
  cockpit and pilot.
- 2048² shadow map that follows the aircraft, with 12-tap rotated Poisson PCF and normal-offset bias. The aircraft
  shadows itself (wings on fuselage, tail on stabilisers).
- Engine exhaust: additive HDR plume shaped in the vertex shader. Length and colour follow the spooled throttle, with
  shock diamonds and an afterburner glow above 80 % throttle, and a point light on the rear fuselage.

**Camera**
- Frame-rate-independent smoothing (`1 − e^(−k·dt)`) with quaternion slerp. This replaces `mix(…, dt·k)`, which was
  frame-rate dependent and could overshoot at low FPS.
- Subtle speed-based FOV (50° base, up to +8° at high speed), and terrain clearance so the camera never goes below the
  ground. No camera shake.
- Orbit camera with smoothed mouse input and a default three-quarter rear view. All original camera modes are kept
  (chase and orbit, toggled with O).

**HUD**
- A vector HUD drawn with ImGui draw lists, scaled with window height (designed for 1080p): boresight, flight-path
  marker, conformal pitch ladder, heading tape, speed and altitude tapes with boxed readouts, IAS and Mach, vertical
  speed, throttle bar with afterburner zone, G, AoA, trim indicator, FPS and frame time, camera mode, PAUSED banner,
  and a low-altitude warning colour below 300 m.
- All the original telemetry is still shown (ALT, SPD, IAS, THR, G, AoA, Trim, FPS). The original ImGui panel is still
  in the code (`#define CLASSIC_HUD 1`).
- F1 controls overlay.

**Post-processing**
- HDR rendering (RGBA16F) with 4× MSAA (configurable 0/2/4/8) and a custom tonemap-aware MSAA resolve.
- Physically based bloom (13-tap downsample with Karis average, tent-filter upsample), deliberately subtle.
- ACES filmic tonemapping, exposure, mild contrast and saturation grading, split toning, vignette, exact sRGB output,
  and dithering against banding. A G-load vignette darkens the screen edges under high G.
- B toggles post-processing for comparison.

**Window handling**
- Default window 1600×900, resizable, DPI aware (sharp on scaled displays), fullscreen with F11 / Alt+Enter or
  `--fullscreen`. All render targets, the projection aspect, HUD scale and fonts follow the window size.
- High-performance GPU export (NVIDIA Optimus / AMD PowerXpress). On this laptop the original ran on the integrated
  AMD GPU; the new build runs on the RTX 3060.

## 3. Modified and new files

Modified:
| File | Purpose of the changes |
|---|---|
| `src/main.cpp` | Launch options, resizable/fullscreen window, HDR + post-FX path, sky/environment updates, exhaust, camera smoothing and FOV, new HUD, display hotkeys, F12 screenshots, benchmark mode. The physics and control code is unchanged. |
| `src/gfx.h`, `src/gfx.cpp` | Shader `#include` preprocessor and uniform-location cache, sRGB textures and anisotropy, OBJ material IDs, `Environment` (shared lighting and atmosphere uniforms), shadow map fixes (depth-compare sampler, target-following light box), render to an offscreen framebuffer, resize support, smoothed orbit controller. Also fixes a pre-existing double draw of mesh children. |
| `src/terrain.h` | Float heightfield, CPU normals/AO/water mask, terrain self-shadow ray-march, detail-tile binding, real `get_terrain_height`. The clipmap ring logic is unchanged. |
| `shaders/terrain.vert`, `terrain.frag` | Bicubic heights with crack-free LOD; full terrain shading (materials, water, shadows, fog, clouds). |
| `shaders/phong.vert`, `phong.frag` | PBR aircraft shading (the file names are kept so the existing material code still works). |
| `shaders/skybox.frag` | Classic skybox converted to HDR (V key). |
| `OpenGL_Flightsim.vcxproj`, `.vcxproj.filters`, `CMakeLists.txt` | Added the new headers and shaders only. Toolset v145, Release x64, `GLM_ENABLE_EXPERIMENTAL`, the vcpkg SDL2 include path and the quoted xcopy post-build commands are unchanged; no DLL-copy commands were added. |

New:
| File | Purpose |
|---|---|
| `src/atmosphere.h` | Sun direction and transmittance, tileable noise texture, `Sky` object (scattering LUT cubemap, sky drawing). |
| `src/aircraft.h` | `AircraftMesh` (opaque pass plus blended canopy pass), `ExhaustPlume`. |
| `src/postfx.h` | HDR/MSAA framebuffers, resolve, bloom chain, composite. |
| `src/hud.h` | Vector HUD, font loading, controls overlay. |
| `shaders/common.glsl` | Shared atmosphere, fog, cloud, BRDF, bicubic and dither functions. |
| `shaders/sky_lut.*`, `sky.*` | Scattering cubemap generation and sky drawing. |
| `shaders/exhaust.*` | Exhaust plume. |
| `shaders/fullscreen.vert`, `post_resolve.frag`, `post_bloom_down.frag`, `post_bloom_up.frag`, `post_composite.frag` | Post-processing. |
| `docs/visual_overhaul/*` | This report and the screenshots (can be deleted freely). |

No assets were added, downloaded or deleted. The HUD uses the Windows system font Bahnschrift at runtime and does not
redistribute it; it falls back to Segoe UI or Consolas, then to the ImGui default font.

## 4. New controls and options

Original controls are unchanged: W/S or Up/Down pitch, A/D or Left/Right roll, Q/E yaw, J/K throttle, N/M trim,
P pause, O camera, I wireframe terrain, mouse orbit, Esc quit.

New keys: F1 controls overlay · F11 or Alt+Enter fullscreen · H HUD · C cloud cover
(0 / 0.25 / 0.45 / 0.7) · `[` `]` sun lower/higher · F12 screenshot (`screenshots\*.bmp`).

Command line: `--width W --height H`, `--fullscreen`, `--msaa N`, `--vsync`, `--benchmark S`, `--screenshot FILE`
with `--delay S`, `--spawn X Y Z`, `--heading DEG`, `--throttle T`, `--orbit`, `--sun ELEV AZIM`, `--clouds C`.

**Default start scene (updated):** spawn (0, 3300, 8000), heading 180° (south, towards the mountain ridges),
sun 7° elevation / 205° azimuth, cloud cover 0.45, chase camera, post-processing on, 4× MSAA, vector HUD
(`new_default_start_1080p.png`). The original presentation paths (photo skybox on V, post-processing off on B) are
only compiled with `#define LEGACY_VISUALS 1` in `main.cpp`; the classic ImGui panel and 3D billboard markers
remain behind `CLASSIC_HUD` / `LEGACY_HUD_MARKERS` (both 0).

## 5. Build and runtime validation

- MSBuild Release|x64 full rebuild: 0 errors. The 6 remaining warnings are all in original code (clipmap index
  count, `std::pow` double-to-float conversions in the clipmap rings, the classic HUD throttle display).
- No shader compile or link errors in any run. The program logs failures, and none were logged.
- Runtime checks that were actually performed: default chase view, orbit view, mountains, low sun, above clouds,
  low altitude, 1280×720 window (HUD scales), `--fullscreen`, F11 toggle at runtime, and synthetic key presses
  (K throttle went to 94 %, D rolled the aircraft right, and the HUD followed). F1, C, `]`, V, B and F12 were each
  exercised; F12 wrote a BMP.
- **Not tested:** the CMake build (only the file lists were updated), joysticks (no device present), and the
  Debug configuration.

## 6. Performance

The scene was the same in every run: default spawn (3000 m, heading east, throttle 0), vsync off, 3 s warm-up, then
the stated duration. The baseline is the original commit (`HEAD`) built from a temporary copy with only a frame timer,
a 1920×1080 window, swap interval 0 and the high-performance GPU export added, so both run on the RTX 3060.

| Build | Resolution | MSAA | Avg FPS | Avg ms | p99 ms | 1 % low FPS |
|---|---|---|---|---|---|---|
| Original | 1920×1080 window | none | 696.5 | 1.44 | 2.00 | – |
| New | 1920×1080 window | 4× | 323.1 | 3.09 | 6.50 | 153.9 |
| New | 1920×1080 window | off | 351.9 | 2.84 | 5.84 | 171.4 |
| New | 1920×1080 fullscreen | 4× | 282.0 | 3.55 | 6.04 | 165.4 |
| New | 1600×900 window (default) | 4× | 324.7 | 3.08 | 5.48 | 182.6 |

The new renderer costs roughly 1.6 ms more per frame than the original at 1080p. It stays far above the 60 FPS target:
even the 1 % lows are about 2.5× the target. The new build was not benchmarked on the integrated AMD GPU.

## 7. Physics and controls

Preserved. `get_keyboard_state`, `move` and `center` are byte-identical to the original (checked with `diff`). So
is the per-frame block that feeds the joystick into the airplane, runs the PID pitch control, sets the throttle and
calls `phi::step_physics`. `flightmodel.h`, `collider.h`, `data.h` and the physics headers were not touched. All
original key bindings still exist. The new launch options (`--spawn`, `--heading`, `--throttle`) only change initial
values before the first physics step.

## 8. Remaining issues and limitations

- The base satellite texture is about 99 m per texel. Procedural detail and the zoom-11 detail tile help, but terrain
  directly below the aircraft at low altitude still looks soft. Only more detailed imagery would fix that.
- Clouds are a single 2D layer, not volumetric: flying through it shows a thin sheet, with no parallax inside it.
- The aircraft texture is a photo with baked-in lighting. It is darkened to approximate a paint albedo, but some
  baked shading remains.
- Throttle and trim keys change by a fixed amount per frame, so their rate depends on frame rate. This is original
  behaviour, kept on purpose to preserve the controls.
- Switching fullscreen at runtime can cause a brief hitch (one HUD FPS sample of 19 FPS was seen right after the
  switch). Sustained performance after the switch was measured at 284 FPS.
- Pressing `[` / `]` re-runs the terrain shadow ray-march on the CPU. Its cost was not measured separately.

## 9. Launch

1. Open `OpenGL_Flightsim.sln` in Visual Studio 2026, select **Release | x64**, and build. The post-build step copies
   `assets` and `shaders` next to the executable.
2. Run `x64\Release\flightsim.exe` from that folder (or F5 in Visual Studio). Example:
   `flightsim.exe --width 1920 --height 1080` or `flightsim.exe --fullscreen`.
3. Press F1 in the sim for the controls.

## 10. Techniques, explained (for a Computer Graphics discussion)

- **HDR + tone mapping.** Lighting is computed in linear physical-ish units in a 16-bit float buffer, so the sun
  (≈20) and the sky (≈1) can coexist. A filmic curve (ACES) then compresses the range for the display, and sRGB
  encoding is applied last. Doing the lighting in linear space and encoding only at the end is what makes blending,
  filtering and lighting mathematically correct.
- **MSAA with a custom resolve.** Multisampling stores several coverage samples per pixel. Resolving HDR samples with
  a plain average makes very bright edges alias, so each sample is weighted by `1/(1+max(r,g,b))` (Karis) and the weighted sum is divided by the sum of the weights, so very bright samples cannot dominate an edge pixel.
- **Bloom.** A mip chain is built by downsampling (13-tap filter; Karis average on the first level to suppress
  fireflies), then upsampled with a tent filter and accumulated. The result approximates the wide, energy-conserving
  glow of a lens's point-spread function, and costs O(pixels) regardless of radius.
- **Atmospheric scattering.** Single scattering integrates, along each view ray, the sunlight scattered toward the
  camera by air molecules (Rayleigh, ∝ λ⁻⁴, which makes the sky blue) and by aerosols (Mie, forward-peaked, which makes
  the haze around the sun), attenuated by transmittance `exp(−∫σ_ext)`. Because it is expensive, it is precomputed
  into a cubemap (a lookup table) and reused for the sky, fog colour, ambient light and reflections.
- **Aerial perspective.** For exponential height fog the optical depth along a ray has a closed form, so each pixel
  gets an exact fog amount. The extinction differs per colour channel, which gives the blue shift of distant terrain.
- **Clouds.** The density comes from fractal Brownian motion (summed octaves of Perlin noise) shaped by a coverage
  threshold. Lighting uses Beer-Lambert absorption sampled toward the sun, the Henyey-Greenstein phase function
  (forward scattering, giving bright edges when looking toward the sun) and a "powder" term for darkened edges facing
  the sun. The same density, projected along the sun direction, gives the cloud shadows on the ground.
- **Terrain clipmap.** Nested rings of grid geometry centred on the camera, each twice the size of the previous one,
  give roughly constant screen-space triangle density over 100+ km. Heights are fetched in the vertex shader; a
  position-based LOD keeps neighbouring rings consistent (no cracks). Bicubic B-spline filtering turns the piecewise
  linear bilinear surface into a C² continuous one.
- **Normal-map and detail anti-aliasing.** `fwidth()` (the screen-space derivative of the texture coordinate) tells
  how large a texture feature is on screen. Detail that would be smaller than a pixel is faded out and turned into
  roughness, which prevents shimmering and moiré.
- **Physically based shading.** The Cook-Torrance microfacet BRDF `D·F·G / (4 N·L N·V)` uses a GGX normal
  distribution, Schlick Fresnel and Smith geometry, so roughness controls highlight size and energy consistently.
  Image-based lighting replaces the constant ambient term with light from the actual sky.
- **Shadow mapping.** The scene is rendered from the sun into a depth texture, and each pixel compares its light-space
  depth with it. Hardware depth comparison (`sampler2DShadow`) gives bilinear PCF per tap; 12 rotated Poisson taps
  soften the edge; polygon offset plus normal-offset bias prevent shadow acne without "peter-panning".
- **Transparency.** The canopy is drawn after all opaque geometry with depth writes disabled and premultiplied alpha
  (`ONE, ONE_MINUS_SRC_ALPHA`), so reflection (additive) and transmission (alpha) are expressed in one blend. The
  exhaust uses pure additive blending, which is order-independent.
- **Frame-rate-independent smoothing.** Exponential smoothing `x += (target − x)·(1 − e^(−k·dt))` gives the same
  motion at 30 FPS and at 300 FPS, unlike `x += (target − x)·k·dt`.
- **Dithering.** Interleaved gradient noise of ±½ LSB before 8-bit quantisation removes banding in the smooth sky
  gradients.
