# Flight Simulator – Ring Challenge Report

An optional checkpoint challenge added to the existing simulator. All screenshots in this folder come from the actual
Release x64 build (`x64\Release\flightsim.exe`) at 1920×1080. Test machine: Windows 11, NVIDIA GeForce RTX 3060
Laptop GPU (driver 621.14), Visual Studio 2026 (MSVC 14.51, toolset v145), OpenGL 4.3 core.

## 1. What was added

- **Two modes.** *Free Flight* is the unchanged simulator and stays the default. *Ring Challenge* is a course of
  10 floating checkpoint rings. **F5** switches modes at any time, and **F6** restarts the challenge from the start
  gate. Neither key had a binding before.
- **Course.** It starts 2 km straight ahead of the default spawn, so the first ring is in view right away, and heads
  south over the green ridges. It descends gently from 3300 m to 2500 m while curving left and then back
  (≈25 km, about 2.5 minutes).
- **Hero ring** (procedural, inspired by the reference image but not a copy of it):
  - a segmented gun-metal frame with amber seams;
  - mint triangle markers and small mint lights;
  - an emissive torus core with a white-gold inner line;
  - an animated spiral and concentric-band interior, with a clear opening in the centre;
  - sparks orbiting the active ring.
- **Passing a ring.** It is detected by a segment/plane test with a radius check. Each ring gives +100 points, a
  short "+100" pop-up, a confirmation chime, a flash, expand and dissolve animation with a burst of sparks, and a
  3 s boost.
- **Boost.** +20 % of the engine's rated thrust for 3 s. It is applied as a force through the existing rigid-body
  physics, with smooth ramps, a refresh-instead-of-stack rule, a speed limit, a longer flame with afterburner glow,
  and +6° of field of view.
- **HUD** (same green vector style): checkpoint `n / 10`, score, distance to the next ring, a bracket around the
  active ring (or an edge arrow when it is off screen), **BOOST ACTIVE** with a bar for the remaining time, and a
  **FLIGHT CHALLENGE COMPLETE** panel showing score, rings and time. All of it is hidden in Free Flight. The F1
  overlay lists F5 and F6.
- **Audio.** Procedural chime, boost whoosh and completion arpeggio, synthesised in code at start-up (no files, no
  downloads). They play on SDL_mixer effect channels, separate from the music hook, so the music is never
  interrupted. Effect peaks are 0.13–0.17 of full scale (the music plays at 65 % gain).

## 2. Controls

| Key | Action |
|---|---|
| F5 | Free Flight ↔ Ring Challenge (entering starts a fresh course; leaving cancels the boost) |
| F6 | Restart the challenge: resets checkpoints and score and puts the aircraft back at the start gate (default spawn, facing ring 1, 500 km/h, wings level, throttle kept) |
| everything else | unchanged (W/S, A/D, Q/E, J/K, N/M, P, O, I, H, C, [ ], F1, F2–F4, F11, F12, Esc) |

Command line: `--challenge` starts in Ring Challenge mode. Testing only: `--autopilot [KMH]` (a test pilot flies the
course through the normal stick inputs), `--capture DIR` (screenshots of every approach, pass and boost, and of the
completion screen), `--exit-on-complete`, `--fps-limit N`.

## 3. Files

New:

| File | Purpose |
|---|---|
| `src/ring_challenge.h` | Gameplay logic, no OpenGL: course, crossing test, `Boost`, `BoostEngine`, `Challenge` state machine, test pilot |
| `src/ring_renderer.h` | Procedural ring geometry and the three render passes |
| `src/sfx.h` | Procedural sound effects (SDL_mixer chunks) |
| `shaders/ring.vert`, `ring.frag` | Frame / markers / core: GGX-lit metal, HDR emissive, aerial perspective, dissolve |
| `shaders/ring_portal.vert`, `ring_portal.frag` | Spiral energy interior and halo (premultiplied alpha) |
| `shaders/ring_sparks.vert`, `ring_sparks.frag` | Stateless point-sprite sparks |
| `tests/ring_challenge_tests.cpp`, `tests/run_tests.bat` | Automated tests (no window needed) |
| `docs/ring_challenge/*` | This report, screenshots and `test_output.txt` |

Modified (only additions; nothing existing was removed):

| File | Change |
|---|---|
| `src/main.cpp` | Includes; options; boost engine attached to the player; course built against the terrain; ring renderer added to the scene; F5 / F6; position before and after the physics step feeds the crossing test; boost → exhaust and FOV; HUD data; sounds; test options. The controls, PID and physics step are untouched. |
| `src/hud.h` | `ChallengeInfo`, challenge panel, target bracket / edge arrow, boost bar, pop-up, completion panel, two help lines, F5 hint at the bottom left |
| `src/aircraft.h` | `ExhaustPlume::boost` (default 0). At 0 the plume's length, intensity and afterburner are exactly as before. |
| `OpenGL_Flightsim.vcxproj`, `.vcxproj.filters`, `CMakeLists.txt` | The new headers and shaders added to the file lists only |

The flight model, terrain, atmosphere, clouds, water, post-processing, music and the separate RacingGames project
were not modified. A backup of the sources from before the work is in `backups/pre_ring_challenge_20261205.zip`
(git-ignored).

## 4. Mathematics and algorithms (presentation notes)

**Model, view and projection.** Each ring is modelled once in "ring units": the ring plane is the local xy plane and
the direction of flight is local +z. It is placed with

`M = T(c) · R · S(s)`, where `R = [right | up | n]` and `s = 80 m`,

so `p_world = M · p_local` and `clip = P · V · M · p_local`. The frame spins about `n` (a time-dependent rotation
inside R). A collected ring grows: `s' = s · (1 + 0.32·easeOut(t))`. Because R is orthonormal and the scale is
uniform, `mat3(M)` transforms normals correctly (up to a normalise).

**Ring orientation.** The tangent at waypoint i is the Catmull-Rom central difference `n = normalize(P[i+1] − P[i−1])`.
The basis that keeps the ring upright is `right = normalize(worldUp × n)`, `up = n × right` (right-handed:
`right × up = n`).

**Procedural torus.** `p(θ,φ) = ((R + r cos φ) cos θ, (R + r cos φ) sin θ, r sin φ)`, with normal
`(cos θ cos φ, sin θ cos φ, sin φ)`. The core uses R = 0.86, r = 0.028, with 160 × 12 segments. The frame blocks are
annular sectors extruded in z (24 blocks, teeth, seams); the markers are triangular prisms.

**Checkpoint detection** (`crossing_test`). The signed distances of the previous and current aircraft positions to
the ring plane are `d0 = (p0 − c)·n` and `d1 = (p1 − c)·n`. The plane was crossed in the direction of flight if
`d0 < 0 ≤ d1`. The intersection point is `x = p0 + t (p1 − p0)` with `t = d0 / (d0 − d1)`, and the pass counts if
`|x − c| ≤ 0.82 s = 65.6 m`.
- The whole segment travelled in the frame is tested, so there is no tunnelling at any speed or frame rate.
- Only the active ring is tested, and it advances immediately, so a ring cannot be collected twice.
- A backwards pass, or a pass outside the opening, does not count.

**Frame-rate-independent boost.** A timer counts down simulated time. The thrust level follows the on/off target with
`level += (target − level)(1 − e^(−k·dt))`, using k = 6 /s to ramp up and k = 4 /s to ramp down. Applying this
for dt₁ and then dt₂ gives exactly the same result as applying it once for dt₁ + dt₂, so the envelope does not depend
on the frame rate (verified below).

The force `F = 0.20 · 75 kN · level · speedLimit` is applied by a second `Engine` object along the aircraft's x axis,
through the same rigid-body integration as the main engine. The velocity is never set directly. When the level is 0
the force is exactly 0, so Free Flight is unchanged bit for bit. `speedLimit` fades the boost out between 1100 and
1250 km/h. Collecting a ring during a boost refreshes the timer, so boosts never stack above +20 %.

**Energy interior.** It is a flat polar disc. Per fragment, with polar coordinates (r, θ):
- logarithmic spiral arms: `s = 3θ/2π + 1.6 ln r − 0.22 t`, arm = `((1 + cos 2πs)/2)^5`;
- inward-drifting bands: `cos(40r − 2.5t)^12`;
- radial profile `smoothstep(0.12, 0.8, r)`, so the centre stays clear;
- a Gaussian halo at the core radius.

Detail smaller than a pixel is faded to its average using `fwidth()`, which prevents shimmering at a distance. The
interior fades when the camera is within ~360 m, so there is no full-screen flash while flying through.

The portal uses premultiplied alpha (`ONE, ONE_MINUS_SRC_ALPHA`): the emitted light is added and the background
behind the bright bands is dimmed slightly (α ≤ 0.6). This keeps the orange saturated against a bright sky after ACES
tone mapping. Purely additive light washed out to white in the first test render.

**HDR, bloom and atmosphere.** Emissive values are in HDR units (core ≈ 4.6, hot line ≈ 9, sun ≈ 20), so the existing
bloom picks up the brightest parts. The solid parts go through the same `applyAerialPerspective` as the terrain.
Light-only layers are multiplied by the fog transmittance `exp(−τ · (0.80, 0.95, 1.20))`.

**Dissolve.** Collected rings fade with an ordered screen-door discard (`ign(pixel) > fade`), so the solid pass stays
opaque and MSAA-friendly. Upcoming rings get a lower "energy" uniform (dim core, no interior, no markers or sparks).

**Stateless particles.** Each spark's position is a closed-form function of its index and the time:
`phase = fract(t / life + hash(i))`. The spark is born on the rim, drifts outwards along a slight spiral and respawns,
so no particle state is stored anywhere. A collected ring reuses the same particles as a radial burst. The point
size is `worldSize · (H/2) · P₁₁ / w_clip`.

**HUD target indicator.** The ring centre is projected with `VP`. If it is on screen, a bracket is drawn, sized by
projecting a point on the rim. If it is off screen or behind the camera, the arrow points along `(x_clip, −y_clip) ·
sign(w_clip)`: the sign corrects the mirroring of points behind the camera.

**Terrain safety.** When the course is built, each ring is checked against the terrain height field (9 × 9 samples
within ±160 m) and lifted if its lowest frame point would be less than 300 m above the terrain. None needed lifting.

## 5. Test results (actually run)

### Automated (`tests\run_tests.bat`): **98 checks passed, 0 failed**
Full output: `test_output.txt`. The tests compile the real `flightmodel.h` / `phi.h` and use the same control path as
`main.cpp` (stick → PID pitch-rate → `step_physics`).

- **Crossing:**
  - centre, just inside (64.6 m) and diagonal passes count;
  - just outside (66.6 m), far outside, backwards, parallel and not-yet-through do not;
  - touching the plane counts exactly once;
  - a 5 km single step still hits;
  - a tilted ring passes the same checks.
- **Frame rate:** straight flight through the whole course at 1000, 300, 144, 60, 30, 10 and 3 FPS (400 m/s)
  collected 10 / 10 each time.
- **Duplicates and order:**
  - Free Flight ignores the rings;
  - 20 back-and-forth passes through ring 1 still score 100;
  - out-of-order rings are ignored;
  - paused frames do not collect;
  - restart resets everything;
  - leaving the challenge cancels the boost, which returns to exactly 0.
- **Boost timing:** the full-strength window ends at 3.001 / 3.003 / 3.007 / 3.017 / 3.033 s at
  1000 / 300 / 144 / 60 / 30 FPS (always within one frame). The impulse is 3.083 s × 20 % at every rate (spread
  < 0.01 %). A retrigger at 1 s ends at 4.01 s with a peak of 1.0 (no stacking).
- **Boost in the flight model (level flight, 6 s):**
  - peak extra thrust exactly 15 000 N;
  - mean speed gain over seconds 3–6: +7.1 to +15.2 km/h;
  - distance gained: +11.7 to +18.8 m, depending on throttle (0 / 50 / 100 %) and step size (1/240 to 1/50 s).
- **Free Flight unchanged:** with an idle boost engine attached, 16.7 s of manoeuvring produces positions and
  velocities that are bit-identical to an airplane without it.
- **Course and terrain (real height map):**
  - legs 2000–2687 m;
  - largest turn between legs 15.3°, steepest climb or descent 2.9°;
  - first ring 2000 m ahead of the spawn, 0.3° off the nose;
  - lowest ring frame point 1165 m above the terrain; lowest straight leg 1047 m above it (±300 m corridor).
- **Playability (simulated):** the test pilot flew the full course through the flight model with stick inputs only.
  It collected 10 / 10 rings at 240, 120, 60 and 50 Hz, at 550 and 750 km/h, passing within 3.5 m of the centres,
  with banks of 45° or less and no missed rings.

### Runtime, in the real simulator

| Check | Result |
|---|---|
| Build | MSBuild Release x64: 0 errors. 6 warnings, all pre-existing (terrain.h ×5 and `thr = throttle` in main.cpp), the same set as before |
| Shaders | No compile or link errors in the final build. The first run found a GLSL error (`active` is a reserved word in the portal shader); it was fixed and later runs logged no shader errors |
| Full course | `--autopilot --capture --exit-on-complete`: 10 / 10 rings collected 1.0–2.5 m from the centres; *FLIGHT CHALLENGE COMPLETE*, score 1000, 151 s |
| Without the test pilot | Synthetic key presses, throttle 60 %, no stick input: ring 1 was collected 32.9 m from the centre just by flying straight from the spawn |
| Mode switching | Synthetic F5 → challenge (HUD and rings appear), F1 overlay, F5 → Free Flight (rings and HUD hidden, screenshot 09), F6 → restart from the start gate. Logged |
| Music | Its position advanced continuously across the switches (5.53 s → 14.44 s → 18.02 s, 0 loops, no restart). The effects run on separate mixer channels |
| Boost vs frame rate | Boost windows in the sim: 3.000–3.006 s (simulated = real time) uncapped at 285–346 FPS; 3.010–3.015 s at a 60 FPS cap; 3.004–3.005 s at 144 FPS. At a 30 FPS cap: 3.02 s simulated but 5.03 s real (see limitations) |
| Boost effect | Every pass logs about +10 to +14 km/h over the 3 s window (for example 590 → 603, 537 → 550 km/h) |

### Performance (1920×1080 window, 4× MSAA, vsync off, 3 s warm-up)

| Run | Avg FPS | Avg ms | p99 ms | 1 % low FPS |
|---|---|---|---|---|
| Free Flight, default spawn, 20 s | 303.5 | 3.30 | 5.95 | 168.1 |
| Ring Challenge, rings in view, 20 s | 302.6 | 3.30 | 5.50 | 181.8 |
| Ring Challenge, test pilot flying through 4 rings, 60 s | 301.7 | 3.31 | 5.88 | 170.1 |

The rings cost well under 0.1 ms per frame. Even the 1 % lows are almost 3× the 60 FPS target.

## 6. Screenshots

| File | Shows |
|---|---|
| `01_first_ring_from_default_spawn.png` | Default start in Ring Challenge mode: ring 1 straight ahead, the rest of the course dimmed, challenge HUD |
| `02_hero_ring_golden_hour.png` | Hero ring at ~450 m, low sun |
| `03_hero_ring_daylight_sun45.png` | The same ring with a 45° sun over green terrain |
| `04_approach_in_a_turn.png` | Spiral interior, mint markers and core during a banked approach |
| `05_checkpoint_collected_boost_active.png` | "+100" pop-up, BOOST ACTIVE bar, longer afterburner, next ring bracketed at 2.6 km |
| `06_boost_afterburner.png` | Boost flame and remaining-time bar |
| `07_flight_challenge_complete.png` | Completion panel (score 1000, 10 / 10, 2:31) |
| `08_controls_overlay_close_to_ring.png` | F1 overlay with F5 / F6, ring at 195 m (interior faded, clear opening) |
| `09_free_flight_after_F5.png` | Back in Free Flight: no rings, no challenge HUD |

## 7. Remaining limitations

- **The boost is physically modest.** +20 % of rated thrust (15 kN on a 10 t jet) adds only about 10–15 km/h, so
  most of the feel comes from the flame, the FOV kick and the sound. The strength is one constant,
  `BOOST_THRUST_FRACTION` in `ring_challenge.h`; about 0.5 would give a clearly felt surge.
- **Slow motion below 50 FPS.** The original main loop caps the physics step at 0.02 s, so below 50 FPS the whole
  simulation, the boost included, runs in slow motion. The boost always lasts 3 s of simulated time, which is real
  time at 50 FPS or more. The cap was left as it is to preserve the physics.
- **Not flown by a person.** Playability rests on the simulated and runtime test pilot, the course limits
  (≤ 15° turns, ≤ 3° slopes, a 131 m opening) and flying through ring 1 with no input.
- **Sound not checked by ear.** The sounds are generated and played (logged as ready), and the music position was
  verified. Their loudness was checked numerically, not by listening: the computed sample peaks after the chunk volume
  are 0.17 (chime), 0.13 (completion) and 0.15 (whoosh) of full scale, short and well below the music, which plays at
  65 % gain. F2 mutes only the music; the effects have their own fixed, quiet level.
- **Fixed course.** F5 starts it wherever the aircraft is (the arrow guides you to ring 1). F6 repositions the
  aircraft at the start gate; this reset is the only time the aircraft is moved.
- **Not tested:** the CMake build (only its file list was updated), joysticks, the Debug configuration.
- **Close-range clipping.** Mint markers and sparks are drawn on the active ring only. The frame is solid geometry,
  so flying through the frame itself (outside the opening) clips the camera through it; no collision was added, as
  specified.
