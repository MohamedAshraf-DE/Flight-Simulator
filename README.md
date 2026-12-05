# ✈️ Flight Simulator | Cinematic Flight & Ring Challenge

**Enhanced edition developed by [Mohamed Ashraf](https://github.com/MohamedAshraf-DE) · 2026**

[![Windows Installer](https://img.shields.io/badge/Windows%20Installer-v1.0.0-0078D4?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/MohamedAshraf-DE/Flight-Simulator/releases/download/v1.0.0/Flight-Simulator-v1.0.0-Windows-x64-Setup.exe) [![Portable ZIP](https://img.shields.io/badge/Portable%20ZIP-v1.0.0-555?style=for-the-badge&logo=github&logoColor=white)](https://github.com/MohamedAshraf-DE/Flight-Simulator/releases/tag/v1.0.0)

**Windows x64 Installer** — download and run Setup for a Start Menu shortcut, an optional desktop shortcut and an uninstaller. The installer includes the required runtime files. Alternatively, extract the portable ZIP and run `flightsim.exe`. No Visual Studio required. The installer is unsigned; Windows may display a SmartScreen warning.

![Flight Simulator — Golden Hour Ring Challenge](docs/ring_challenge/02_hero_ring_golden_hour.png)

A real-time **3D flight simulator** built with **C++ and OpenGL**, combining realistic aircraft dynamics, cinematic mountain landscapes, atmospheric lighting, and an interactive aerial checkpoint challenge.

Developed by **Mohamed Ashraf** as a Computer Graphics project, this enhanced edition brings cinematic rendering, a redesigned HUD, interactive checkpoint gameplay, and audio to an open-source flight simulation foundation.

---

## 🎬 Official Cinematic Trailer

https://github.com/user-attachments/assets/28890bc1-49a8-45fc-9b0b-f27ed86bb94a

**45 seconds · Full HD 1080p · Actual gameplay footage**

---

## 🌟 Why This Project Matters

### 🎮 For Players & Flight Enthusiasts
- Explore mountain landscapes in a cinematic Free Flight mode.
- Fly through 10 glowing aerial checkpoints, earn points, and activate temporary speed boosts.
- Experience atmospheric lighting, dynamic clouds, smooth camera movement, and a fighter-style HUD.

### 🖥️ For Computer Graphics & Game Developers
- Explore real-time 3D rendering using OpenGL and GLSL shaders.
- See how procedural geometry, shading, shadow mapping, atmospheric scattering and post-processing work together.
- Understand how collision detection and interactive gameplay integrate with a rigid-body flight simulation.

---

## ✨ Features & Highlights

| Feature | Description |
|---------|-------------|
| 🌄 Cinematic Environment | Golden-hour lighting, mountain terrain, atmospheric haze, procedural clouds and reflective lakes. |
| ✈️ Flight Simulation | Existing aerodynamic flight model, aircraft attitude, thrust and flight controls. |
| 💫 Interactive Ring Challenge | 10 procedurally rendered checkpoints across an approximately 25 km aerial course. |
| ⚡ Speed Boost | Each successful checkpoint awards 100 points and activates a three-second thrust boost. |
| 🔥 Aircraft Rendering | Physically based material shading, reflective canopy, shadows and animated engine exhaust. |
| 🎯 Fighter HUD | Live flight telemetry, checkpoint count, score, guidance indicators and boost timer. |
| 🎥 Cinematic Camera | Smooth chase and orbit views, with speed-sensitive field of view. |
| 🎨 Image Quality | HDR rendering, bloom, filmic tone mapping and 4× MSAA. |
| 🎵 Audio | Procedural checkpoint and boost sounds, with optional local background music. |

---

## 📸 Screenshots

### 🌅 Golden Hour & Mountain Flight

![Cinematic mountain flight](docs/visual_overhaul/after_mountains.png)

![Low sun and atmospheric lighting](docs/visual_overhaul/after_low_sun.png)

### 💫 Ring Challenge

| Daylight checkpoint | Banked approach |
|:---:|:---:|
| ![Daylight ring](docs/ring_challenge/03_hero_ring_daylight_sun45.png) | ![Approaching a ring](docs/ring_challenge/04_approach_in_a_turn.png) |
| **Checkpoint collected & boost** | **Challenge completed** |
| ![Boost active](docs/ring_challenge/05_checkpoint_collected_boost_active.png) | ![Completion screen](docs/ring_challenge/07_flight_challenge_complete.png) |

### 🔄 Before & After

| Original simulator | Enhanced simulator |
|:---:|:---:|
| ![Original graphics](docs/visual_overhaul/before_default_1080p.png) | ![New default scene](docs/visual_overhaul/new_default_start_1080p.png) |

All screenshots show the actual simulator.

---

## 🎮 Game Modes

| Mode | Description |
|------|-------------|
| **Free Flight** | Explore the landscape freely using the default flight physics. |
| **Ring Challenge** | Navigate 10 checkpoints in sequence, earn up to 1,000 points, and complete the course. |

Press **F5** to switch modes and **F6** to restart the challenge from the start gate.

## ⌨️ Controls

| Key | Action |
|-----|--------|
| W / S or ↑ / ↓ | Pitch |
| A / D or ← / → | Roll |
| Q / E | Yaw |
| J / K | Decrease / increase throttle |
| N / M | Decrease / increase trim |
| P | Pause |
| O | Switch chase / orbit camera |
| I | Terrain wireframe |
| H | Toggle HUD |
| C | Change cloud coverage |
| `[` / `]` | Lower / raise the sun |
| F1 | Controls overlay |
| F2 | Mute / unmute music |
| F3 / F4 | Decrease / increase music volume |
| F5 | Switch Free Flight / Ring Challenge |
| F6 | Restart challenge |
| F11 / Alt + Enter | Fullscreen |
| F12 | Screenshot |
| Esc | Exit |

---

## 🚀 How to Build from Source

### 1. Prerequisites

- Windows 10/11, 64-bit
- Visual Studio 2026 with **Desktop development with C++** (MSVC v145)
- OpenGL 4.3-compatible GPU and driver
- [vcpkg](https://github.com/microsoft/vcpkg), installed at `C:\vcpkg` for the existing project configuration

### 2. Clone the repository

```powershell
git clone https://github.com/MohamedAshraf-DE/Flight-Simulator.git
cd Flight-Simulator
```

### 3. Install dependencies

```powershell
C:\vcpkg\vcpkg.exe install sdl2:x64-windows glew:x64-windows glm:x64-windows sdl2-mixer:x64-windows
C:\vcpkg\vcpkg.exe integrate install
```

If vcpkg is installed elsewhere, adjust the project's SDL2 include path and vcpkg bin/lib properties accordingly.

### 4. Build & launch

1. Open `OpenGL_Flightsim.sln` in Visual Studio.
2. Select **Release | x64**.
3. Build the solution with **Ctrl + Shift + B**.
4. Launch from the output directory:

```powershell
cd .\x64\Release
.\flightsim.exe
```

To start directly in Ring Challenge mode at 1080p:

```powershell
.\flightsim.exe --challenge --width 1920 --height 1080
```

The build copies the required assets and shaders into the output directory.

> **Optional music:** Place an MP3 you have permission to use at `OpenGL_Flightsim/assets/music/background.mp3` before building. It is not distributed with this repository, and the simulator works without it.

---

## 🛠️ Technical Details

| Technology | Role |
|------------|------|
| C++20 | Application, flight simulation and gameplay logic |
| OpenGL 4.3 & GLSL | Real-time rendering and GPU shaders |
| SDL2 & SDL2_mixer | Window/input handling and audio |
| GLM | Vectors, matrices and transformations |
| GLEW | OpenGL function loading |
| Dear ImGui | Interface and HUD support |
| dr_mp3 | Optional MP3 decoding |

### Computer Graphics Techniques

- Model, view and projection transformations
- Rayleigh and Mie atmospheric scattering
- Terrain heightmaps and shadow mapping
- GGX physically based material shading
- Procedural torus geometry and animated shader effects
- Segment–plane intersection for checkpoint detection
- HDR bloom, tone mapping and multisample anti-aliasing

### Project Structure

```text
Flight-Simulator/
├── OpenGL_Flightsim/
│   ├── src/          # Flight, rendering, gameplay, HUD and audio
│   ├── shaders/      # GLSL graphics pipeline
│   ├── assets/       # Aircraft, terrain and textures
│   └── tests/        # Ring challenge tests
├── docs/
│   ├── visual_overhaul/
│   └── ring_challenge/
├── OpenGL_Flightsim.sln
├── LICENSE
└── README.md
```

---

## 📊 Performance & Testing

Reported Release x64 benchmark on an **NVIDIA RTX 3060 Laptop GPU**, 1920×1080, 4× MSAA, VSync off:

| Scenario | Average FPS | 1% Low FPS |
|----------|------------:|-----------:|
| Free Flight | 303.5 | 168.1 |
| Ring Challenge — rings visible | 302.6 | 181.8 |
| Ring Challenge — flying through checkpoints | 301.7 | 170.1 |

- ✅ **98 automated checks passed**, 0 failed.
- ✅ Release x64 build completed with 0 errors and 6 pre-existing warnings.
- ✅ Full automated flight completed all 10 rings with 1,000 points in 151 seconds.
- ✅ Final shader compilation and linking succeeded.

Performance varies by hardware. The full-course test used an automated test pilot; manual full-course completion, Debug, CMake and joystick configurations were not verified.

### 📚 Development Reports

- [Visual Overhaul Report](docs/visual_overhaul/VISUAL_OVERHAUL_REPORT.md) — rendering pipeline, visual improvements and benchmark results.
- [Ring Challenge Report](docs/ring_challenge/RING_CHALLENGE_REPORT.md) — procedural geometry, gameplay mathematics, testing and limitations.

---

## 📞 Contact & Portfolio

**Mohamed Ashraf**

- 🌐 [Portfolio](https://mohamed-ashraf-github-io.vercel.app/)
- 🔗 [LinkedIn](https://www.linkedin.com/in/mohamed--ashraff)
- 🐙 [GitHub](https://github.com/MohamedAshraf-DE)

---

## 📄 License & Attribution

**Enhanced edition (2026): Mohamed Ashraf** — cinematic graphics, HUD, audio and ring challenge development.

The simulation foundation is based on [OpenGL_Flightsim](https://github.com/gue-ni/OpenGL_Flightsim) by Jakob Maier (2023).

Distributed under the [MIT License](LICENSE), with copyright notices for the original code and the new modifications. Third-party assets and libraries remain subject to their respective terms.
