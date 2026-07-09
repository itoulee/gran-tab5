# Tab5 Granular Synth — Design Spec

**Date:** 2026-07-09  
**Status:** Implemented (v1)  
**Hardware:** M5Stack Tab5 (ESP32-P4), 5″ 1280×720, ES8388  

## Goals

- Replace FM-1 with a **playable granular** instrument on Tab5.
- Desktop mock shares the same portable `gran::` C++ engine.
- v1 source: **built-in generated mono buffers** (no SD / mic).
- Performance UI: piano + knobs + light FX.

## Architecture

```
shared/include/gran/   types, engine, buffers
shared/src/            engine.cpp, buffers.cpp, presets.cpp
desktop/               Win32 + miniaudio
firmware/              PlatformIO + lib/gran (mirror of shared)
```

**Audio:** 48 kHz stereo float `render()`; device uses 64-frame blocks, 4 voices, ≤32 grains.

## Engine model

- **Voice** = note cloud with ADSR; spawns grains at `density` (Hz).
- **Grain** = Hann-windowed buffer read with pitch ratio, reverse, pan.
- **Buffers** (1 s mono each): SinePad, SawStack, NoiseHit, Pluck, FMEvolve, Chord.
- **FX:** filter, drive, delay, reverb.

## UI modes

HOME · GRAIN · ENV · BUF · FX · BANK

## Out of scope (v1)

SD/WAV load, mic record, arp/seq, USB MIDI, DX7 SysEx.
