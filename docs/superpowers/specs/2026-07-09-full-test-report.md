# Full function test report — FM-1 engine + Tab5 stability

**Date:** 2026-07-09  
**Desktop suite:** `desktop/build/Release/fm1_full_test.exe`  
**Result:** **38 passed, 0 failed**

## Engine tests (desktop)

| Area | Result |
|------|--------|
| Engine / presets alloc | PASS |
| Note on/off audio | PASS |
| All 32 algorithms finite + sound | PASS (0 silent) |
| 12-voice poly stress | PASS |
| 128 presets load | PASS |
| save/load preset slot | PASS |
| Bank export/import `.fm1b` | PASS |
| MIDI note / CC7 / PC | PASS |
| Arpeggiator | PASS |
| Sequencer play + record | PASS |
| Swing + pattern chain | PASS |
| All FX on | PASS |
| LFO | PASS |
| Octave clamp | PASS |
| DX7 SysEx 155 + framed | PASS |
| 2s random soak (no NaN) | PASS (peak≈0.59) |
| Mono mode | PASS |

## On-device freeze root causes addressed (v2.3)

1. **Full-screen redraw loops** → partial UI only  
2. **Mutex hold during heavy draw** → timed short locks  
3. **Audio busy-wait forever** → bounded wait + drop counter  
4. **Single PCM buffer reuse** → triple buffer  
5. **NVS 128-patch blob** → save **current patch only**  
6. **INIT rebuilds 128 bank** → just reload preset 0  
7. **SD hang at boot** → SD removed from boot path  
8. **CPU overload** → 4 voices, 64-frame blocks, lighter FX defaults  
9. **Watchdog** → `esp_task_wdt` fed in loop + audio task  

## How to re-run desktop suite

```powershell
cd desktop
cmake --build build --config Release --target fm1_full_test
.\build\Release\fm1_full_test.exe
```

## Manual Tab5 checklist (after flash)

1. Boot beep + UI shows `ok`  
2. Play piano 30s — no freeze, keys light only  
3. Change modes HOME/PATCH/ALG — still responsive  
4. Drag Level knob — only knob updates  
5. SAVE pad — status `saved Pxxx`  
6. ARP on + hold chord  
7. SEQ PLAY  
8. OCT± / OP±  
9. Watch `dropN` in info bar — should stay low  

If it freezes, note: last pad pressed, `drop` value, whether beep worked.
