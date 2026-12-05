# Windows installer

The installer is per-user and contains the game, assets, shaders and the app-local MSVC runtime. It adds Start Menu and optional desktop shortcuts, uses the cinematic icon and registers an uninstaller. No background MP3 is distributed. It is unsigned and Windows may display a SmartScreen prompt.

## Build locally

1. Pull the latest main branch, then rebuild the solution in Visual Studio 2026, Release | x64 (this embeds the updated icon into flightsim.exe).
2. Install [Inno Setup](https://jrsoftware.org/isinfo.php).
3. From the repository root, run:

```powershell
powershell -ExecutionPolicy Bypass -File .\installer\Build-Installer.ps1
```

The output is `dist/Flight-Simulator-v1.0.0-Windows-x64-Setup.exe`.

Alternatively, use `-PortableZip <path>` to package the verified v1.0.0 release ZIP with the new setup and shortcut icons. That older executable retains its original embedded icon. The script checks the ZIP SHA-256 before extraction.

Test installing to a clean directory, launch via the shortcut, verify the ring challenge and uninstall before distribution. Windows 10/11 x64 and an OpenGL 4.3-compatible driver are required.
