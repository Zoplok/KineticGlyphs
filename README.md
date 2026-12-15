# KineticGlyphs

A production-ready, Multi-Frame Rendering (MFR)-safe C++ Adobe After Effects Effect plugin that procedurally rasterizes and animates custom typography directly inside `PF_EffectWorld` using [`stb_truetype.h`](third_party/stb_truetype.h) with zero external dynamic library dependencies.

## Features

- **MFR & SmartFX Ready**: Enables `PF_OutFlag2_SUPPORTS_THREADED_RENDERING`, `PF_OutFlag2_SUPPORTS_SMART_RENDER`, `PF_OutFlag2_FLOAT_COLOR_AWARE`, and `PF_OutFlag_DEEP_COLOR_AWARE` with zero mutable global state.
- **8-bit, 16-bit, and 32-bit Float Rendering**: Templated premultiplied Porter-Duff Source-Over pixel compositor (`PF_Pixel8`, `PF_Pixel16`, `PF_PixelFloat`).
- **Thread-Safe Font & Glyph Cache**: Mutex-protected `std::shared_ptr` font face and glyph coverage cache keyed by font path, quantized pixel size, and Unicode codepoint.
- **Persistent UTF-8 Text & Font Paths**: Stored inside `PF_ArbitraryH` parameters with full flatten/unflatten/copy/dispose/compare/print/scan handlers for `.aep` serialization and undo/redo.
- **Native OS Dialogs**: Win32 `DialogBoxIndirectParamW` / `GetOpenFileNameW` on Windows and Cocoa `NSAlert` + `NSTextField` / `NSOpenPanel` on macOS.
- **4 Animation Presets**: `Slide Up & Fade`, `Scale Pop`, `Random Scatter`, and `Wave Bounce` with per-character stagger and kerning.

## Project Structure

```text
KineticGlyphs/
├── CMakeLists.txt
├── src/
│   ├── KineticGlyphs.h
│   ├── KineticGlyphs.cpp
│   ├── KineticGlyphsPiPL.r
│   ├── FontRenderer.h
│   ├── FontRenderer.cpp
│   ├── PlatformDialog.h
│   ├── PlatformDialog_Win.cpp
│   └── PlatformDialog_Mac.mm
└── third_party/
    └── stb_truetype.h
```

## Build & Install

### Windows 11 (Visual Studio 2022)

```powershell
$env:AE_SDK_ROOT = "C:\SDKs\AfterEffectsSDK"
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DAE_SDK_ROOT="$env:AE_SDK_ROOT"
cmake --build build-win --config Release --parallel

$aePlugins = "C:\Program Files\Adobe\Adobe After Effects 2026\Support Files\Plug-ins\Kinetic Typography"
New-Item -ItemType Directory -Force -Path $aePlugins | Out-Null
Copy-Item ".\build-win\Release\KineticGlyphs.aex" -Destination $aePlugins -Force
```

### macOS (Xcode Universal `x86_64` + `arm64`)

```bash
export AE_SDK_ROOT="/path/to/AfterEffectsSDK"
cmake -S . -B build-mac -G Xcode \
  -DAE_SDK_ROOT="$AE_SDK_ROOT" \
  -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64"
cmake --build build-mac --config Release

sudo mkdir -p "/Applications/Adobe After Effects 2026/Plug-ins/Kinetic Typography"
sudo cp -R "./build-mac/Release/KineticGlyphs.plugin" "/Applications/Adobe After Effects 2026/Plug-ins/Kinetic Typography/"
```
