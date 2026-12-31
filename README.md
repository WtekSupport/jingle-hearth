# Jingle Hearth — Christmas Fireplace Screensaver

![Jingle Hearth fireplace preview](assets/fireplace-preview.gif)

**[Watch the video with sound (Releases)](https://github.com/WtekSupport/jingle-hearth/releases/latest)**

Warm up your winter evenings right on your desktop. **Jingle Hearth** is a tiny, self-contained Windows screensaver (`Fireplace.scr`, ~1 MB) where **every flame, log, brick, spark, candle drip, bauble reflection, and bell note is generated procedurally in real time** — zero videos, zero photos, zero audio samples.

> **Pure code, pure holiday coziness.**  
> Windows 10 (22H2) / Windows 11 · x64 · Direct3D 11 Compute Shaders · Real-time WASAPI Audio

---

## Quick Install (2 Steps)

1. Download **`Fireplace.scr`** from the [**Latest Release**](https://github.com/WtekSupport/jingle-hearth/releases/latest).
2. Right-click **`Fireplace.scr`** → **Install**. Windows Screen Saver Settings opens with **Fireplace** selected — click **Settings…** to tweak volume, quality, fire intensity, decor, and optional mantel clock.

> **Heads-up about Windows SmartScreen / unsigned binaries**  
> `Fireplace.scr` is **not code-signed**, so Windows SmartScreen or your antivirus may show an *"Unknown publisher"* warning when you first download or install it. That is expected for an independent open-source release. You can always inspect the source code and build it yourself with `build.bat` or CMake.

---

## Features

- **Volumetric GPU Fire Simulation** — real-time 3D Eulerian fluid solver (velocity, temperature, fuel, smoke, advection, buoyancy, vorticity confinement, Jacobi pressure projection) rendered with curl-noise raymarching and depth occlusion around the burning logs.
- **Cozy Winter Scene** — sooty brick arch, polished stone hearth, wrought-iron grate & andirons, 5 charred procedural logs with glowing ember cracks, varnished wooden mantelpiece, optional clock showing local Windows time, **6 flickering candles with melted wax drips**, gently **swaying stockings**, a **plush white bunny** with fire-reflecting glass bead eyes, and **Christmas tree boughs with glossy glass baubles** reflecting the live flames.
- **Graceful Embers & Sparks** — GPU-simulated sparks burst on crackling wood pops and drift slowly upward in the live fire velocity field.
- **Real-Time *Jingle Bells* & Fireplace Audio** — 48 kHz stereo float synthesis via WASAPI shared mode with bright bell chimes, rhythmic sleigh bells, warm pad & bass, wooden room reverb, low flame roar, and synchronized crackles. (Silently continues if no audio device is attached.)
- **Proper Windows Screensaver Behavior** — supports `/s`, `/p <HWND>`, `/c`, `/c:<HWND>`, Per-Monitor DPI v2, multi-monitor setups (soft fire glow on brick or pure black on secondary screens), smooth 3 s fade-in and 150 ms fade-out on exit, settings stored in `HKCU\Software\Fireplace`.
- **Single Self-Contained File** — static CRT (`/MT`), all 18 HLSL shaders pre-compiled with `fxc.exe` and LZMS-compressed inside (**~298 KB**), no extra runtimes, no network, no telemetry, no admin rights required.

---

## Settings

Stored under `HKCU\Software\Fireplace`:

| Setting | Options | Default |
|---|---|---|
| Music volume | 0–100% | 35% |
| Fireplace volume | 0–100% | 50% |
| Quality | Auto / Low / Medium / High | Auto |
| Fire intensity | Smoldering / Calm / Bright | Calm |
| Other monitors | Glow / Black | Glow |
| Holiday decor | On / Off | On |
| Mantel clock | On / Off | Off |

---

## Build from Source

Requires **Visual Studio 2022** (Desktop development with C++) and the **Windows 10/11 SDK**.

### Option 1: One-click script
```bat
build.bat
```
Produces `Fireplace.scr` in the repository root.

### Option 2: CMake
```bat
cmake -B build -A x64
cmake --build build --config Release
```

## Command-Line Arguments

- `/s` — launch fullscreen across all monitors
- `/p <HWND>` — preview thumbnail inside Windows Screen Saver Settings (muted)
- `/c` or `/c:<HWND>` — open Settings dialog
- *(no arguments)* — open Settings dialog

Case-insensitive; both `/` and `-` prefixes are accepted.

## License

[MIT](LICENSE) · *Jingle Bells* by James Pierpont (1857) is in the public domain.
