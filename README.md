# Tab5 FM-1 Emulator

Playable **m-vave FM-1 style** 6-operator FM synthesizer for **M5Stack Tab5** (ESP32-P4), with a **Windows desktop mock** that uses the **same C++ DSP engine**.

Design spec: [`docs/superpowers/specs/2026-07-09-tab5-fm1-design.md`](docs/superpowers/specs/2026-07-09-tab5-fm1-design.md)

## Features (v1)

| Feature | Status |
|--------|--------|
| 6-op FM, 32 algorithms | Yes |
| Up to 8–12 voices | Yes (default 8) |
| 128 factory presets | Yes |
| 27-key piano + OCT± | Yes |
| Arpeggiator (7 modes) | Yes |
| 16-step × 16-pattern sequencer | Yes |
| FX: filter, dist, chorus, phaser, delay, reverb | Yes |
| Touch UI (Tab5) / mouse+keys (desktop) | Yes |
| MIDI / BLE / SysEx | Later |

## Layout

```
shared/          Portable FM engine (C++)
desktop/         Windows mock (miniaudio + Win32 UI)
firmware/        PlatformIO Arduino firmware for Tab5
docs/            Design specs
```

## Desktop mock (Windows)

Requirements: CMake, C++17 compiler (MSVC or MinGW).

```powershell
cd desktop
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\fm1_desktop.exe
```

Or with Ninja/MinGW:

```powershell
cd desktop
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\fm1_desktop.exe
```

### Controls

| Input | Action |
|-------|--------|
| Click piano / A W S D F… row | Play notes |
| Z / X | Octave down / up |
| [ / ] | Previous / next preset |
| - / = | Algorithm − / + |
| F1–F7 | HOME … SEQ modes |
| Space | All notes off (panic) |
| Drag knobs (K1–K7) | Edit parameters |
| Function pads | Arp, seq, write, init, OP±, OCT± |

## Tab5 firmware

Requirements: [PlatformIO](https://platformio.org/), USB cable, Tab5 in download mode if needed.

```powershell
cd firmware
pio run -t upload
pio device monitor
```

Hardware: ESP32-P4 Tab5, ES8388 speaker/headphones via **M5Unified** `M5.Speaker`.

### On-device UI

- Top: HOME / PATCH / OP / ALG / FX / ARP / SEQ  
- Center: context + algorithm grid  
- Right: virtual knobs (drag vertically)  
- Mid: function pads  
- Bottom: 27-key multi-touch piano  

## Shared engine API

```cpp
#include "fm1/engine.hpp"

fm1::Engine eng;
eng.set_sample_rate(48000);
eng.note_on(60, 0.9f);
eng.render(interleaved_stereo_float, frames);
eng.note_off(60);
```

## Flash notes (Tab5)

1. Hold **reset** ~2s until green LED blinks rapidly → download mode.  
2. `pio run -t upload`  
3. Use latest **M5Unified ≥ 0.2.17** / **M5GFX ≥ 0.2.22** for ST7123/ST7121 panels.

## License

Project code: MIT (unless noted).  
`desktop/miniaudio.h`: unlicense / MIT-0 (see file header).  
FM-1 is a product of m-vave; this is an independent educational emulator, not affiliated.
