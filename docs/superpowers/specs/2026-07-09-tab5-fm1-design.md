# Tab5 FM-1 Emulator — Design Spec

**Date:** 2026-07-09  
**Status:** Approved for implementation  
**Hardware:** M5Stack Tab5 (ESP32-P4 + ESP32-C6, 5″ 1280×720, ES8388)  
**Reference:** m-vave FM-1 (6-op FM, 32 algs, 128 presets, arp, seq, 6 FX)

## Goals (v1)

- Playable on-device FM synthesizer on Tab5.
- Desktop PC mock using the **same** portable C++ DSP engine.
- Touch-only performance (no MIDI in v1).
- PlatformIO + Arduino for firmware.

## Architecture

```
shared/     Portable C++ DSP (no Arduino / no SDL)
firmware/   PlatformIO · M5Unified · M5GFX · ES8388 I2S
desktop/    Host audio + keyboard/mouse UI · links shared/
```

**Audio contract:** 48 kHz stereo; engine fills blocks (256 frames); API: `note_on` / `note_off` / `all_notes_off` + patch/param edits.

**Out of scope (v1):** USB/BLE/jack MIDI, FM SysEx import, Wi‑Fi features.

## Feature parity

| FM-1 | v1 |
|------|-----|
| 6 operators | Ratio/fixed, level, feedback, ADSR-style EG, detune |
| 32 algorithms | DX7-compatible routing 1–32 |
| Polyphony | 8 voices default, up to 12 if CPU allows |
| 128 presets | Factory bank + user save (NVS / file) |
| 27-key + OCT± | On-screen piano + octave shift |
| Arp (7 modes) | Up/Down/Incl/Excl/Bi/Random/Order |
| Sequencer | 16 steps × 16 patterns, rec/play |
| FX chain | Filter → Dist → Chorus → Phaser → Delay → Reverb |
| MIDI | Deferred |

## UI

Landscape 1280×720 (desktop mirrors layout):

- Top: mode bar (HOME, PATCH, OP, ALG, FX, ARP, SEQ) + BPM, OCT±, POLY
- Center: context panel + 7 virtual knobs
- Mid: 12 function pads
- Bottom: 27-key piano (multi-touch)

Desktop: mouse = touch; QWERTY piano slice; Space = panic.

## Project layout

```
shared/include/fm1/   public headers
shared/src/           engine, voice, eg, alg, arp, seq, fx, presets
firmware/             platformio.ini + src (UI + I2S HAL)
desktop/              CMake + host main
data/                 factory preset bank (generated or static)
docs/superpowers/specs/
```

## Data flow

1. UI / keyboard → note & param events on main/UI thread.
2. Engine lock-free or short mutex: apply events, render float block.
3. HAL converts to int16 stereo → I2S (Tab5) or host device (desktop).
4. Arp/seq run on audio timeline (sample-accurate step clocks).

## Error handling

- Voice steal: drop oldest if poly full.
- Audio underrun: output silence for that block; log once.
- Corrupt preset: fall back to init patch.
- Headphone detect (Tab5): mute speaker when HP_DET active (HAL).

## Testing

- Shared unit-style checks: algorithm graph non-silent carriers, EG reaches zero, seq step advance.
- Desktop: manual play test, CPU meter optional.
- Firmware: compile for `esp32-p4`; play through speaker/HP.

## Phased delivery

1. Shared engine + factory init patch + desktop audio/keyboard  
2. Full UI modes on desktop  
3. Tab5 firmware shell + I2S + touch piano  
4. Presets save/load, polish FX/arp/seq  

## Decisions log

- Approach: shared C++ + dual UIs  
- Framework: PlatformIO + Arduino  
- Input v1: touch only  
- Targets: PC mock + Tab5  
