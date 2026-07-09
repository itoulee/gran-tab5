# Tab5 Granular Synth

Playable **granular synthesizer** for **M5Stack Tab5** (ESP32-P4), with a **Windows desktop** mock using the **same C++ engine**.

Built-in generated sample buffers (no SD / mic required for v1). Touch piano + grain parameters + light FX.

## Features

- **Granular engine**: position, size, density, spray, pitch, reverse, pan spread  
- **6 built-in buffers**: SinePad, SawStack, NoiseHit, Pluck, FMEvolve, Chord  
- **16 factory presets**  
- **Stereo FX**: filter, drive, delay, reverb  
- **Poly / mono**, octave shift, NVS patch save (device)  
- Desktop + device share `shared/` engine  

## Desktop (Windows)

```powershell
cd desktop
cmake -B build
cmake --build build --config Release
.\build\Release\gran_smoke.exe
.\build\Release\gran_desktop.exe
```

| Input | Action |
|-------|--------|
| Piano / A–L keys | Notes |
| F1–F6 | HOME / GRAIN / ENV / BUF / FX / BANK |
| Drag knobs | Parameters |
| Pads | INIT, SAVE, POLY, PREV/NEXT, BUF±, OCT±, PANIC, MONO, LOAD |
| Space | Panic |

## Tab5 firmware

```powershell
cd firmware
python -m platformio run -t upload --upload-port COM4
```

**Modes:** HOME · GRAIN · ENV · BUF · FX · BANK  
**Pads:** INIT · SAVE · POLY · PREV · NEXT · BUF− · BUF+ · OCT− · OCT+ · PANIC · MONO · LOAD  

## Layout

```
shared/     Portable granular engine (gran::)
desktop/    Win32 + miniaudio mock
firmware/   PlatformIO Tab5 app (lib/gran mirrors shared)
```

## License

Project: MIT. `miniaudio.h`: see file header.
