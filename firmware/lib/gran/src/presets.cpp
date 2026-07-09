#include "gran/engine.hpp"

#include <cstring>

namespace gran {

void init_default_patch(Patch& p) {
  p = Patch{};
  p.set_name("Init");
  p.master_level = 0.7f;
  p.grain.position = 0.2f;
  p.grain.grain_size_ms = 45.f;
  p.grain.density = 16.f;
  p.grain.spray = 0.12f;
  p.grain.pitch = 1.f;
  p.grain.pitch_spray = 0.04f;
  p.grain.reverse = 0.f;
  p.grain.pan_spread = 0.4f;
  p.grain.buffer_id = 0;
  p.env.attack = 0.02f;
  p.env.decay = 0.25f;
  p.env.sustain = 0.8f;
  p.env.release = 0.4f;
  p.fx.filter_on = true;
  p.fx.cutoff = 0.88f;
  p.fx.resonance = 0.1f;
  p.fx.drive_on = false;
  p.fx.delay_on = false;
  p.fx.reverb_on = true;
  p.fx.reverb_mix = 0.22f;
}

void build_factory_bank(Patch* presets, int count) {
  if (!presets || count <= 0) return;
  for (int i = 0; i < count; ++i) init_default_patch(presets[i]);

  auto set = [&](int i, const char* name, auto fn) {
    if (i < 0 || i >= count) return;
    init_default_patch(presets[i]);
    presets[i].set_name(name);
    fn(presets[i]);
  };

  set(0, "Init", [](Patch&) {});

  set(1, "SoftCloud", [](Patch& p) {
    p.grain.buffer_id = 0;
    p.grain.density = 22.f;
    p.grain.grain_size_ms = 80.f;
    p.grain.spray = 0.25f;
    p.grain.pitch_spray = 0.02f;
    p.fx.reverb_mix = 0.35f;
    p.fx.cutoff = 0.7f;
  });

  set(2, "SawGrain", [](Patch& p) {
    p.grain.buffer_id = 1;
    p.grain.density = 14.f;
    p.grain.grain_size_ms = 30.f;
    p.grain.spray = 0.08f;
    p.grain.pitch = 1.f;
    p.fx.cutoff = 0.55f;
    p.fx.resonance = 0.25f;
    p.fx.drive_on = true;
    p.fx.drive = 0.3f;
  });

  set(3, "Scatter", [](Patch& p) {
    p.grain.buffer_id = 2;
    p.grain.density = 28.f;
    p.grain.grain_size_ms = 18.f;
    p.grain.spray = 0.55f;
    p.grain.pitch_spray = 0.35f;
    p.grain.reverse = 0.4f;
    p.fx.delay_on = true;
    p.fx.delay_mix = 0.3f;
    p.fx.reverb_mix = 0.15f;
  });

  set(4, "PluckCloud", [](Patch& p) {
    p.grain.buffer_id = 3;
    p.grain.position = 0.05f;
    p.grain.density = 12.f;
    p.grain.grain_size_ms = 55.f;
    p.grain.spray = 0.05f;
    p.env.attack = 0.005f;
    p.env.decay = 0.4f;
    p.env.sustain = 0.35f;
    p.env.release = 0.5f;
  });

  set(5, "FMDust", [](Patch& p) {
    p.grain.buffer_id = 4;
    p.grain.density = 20.f;
    p.grain.grain_size_ms = 35.f;
    p.grain.spray = 0.3f;
    p.grain.pitch_spray = 0.12f;
    p.fx.cutoff = 0.65f;
    p.fx.reverb_mix = 0.28f;
  });

  set(6, "ChordPad", [](Patch& p) {
    p.grain.buffer_id = 5;
    p.grain.density = 10.f;
    p.grain.grain_size_ms = 120.f;
    p.grain.spray = 0.1f;
    p.grain.pitch = 0.5f;
    p.env.attack = 0.15f;
    p.env.release = 0.8f;
    p.fx.reverb_mix = 0.4f;
    p.fx.cutoff = 0.75f;
  });

  set(7, "Reverse", [](Patch& p) {
    p.grain.buffer_id = 0;
    p.grain.reverse = 0.85f;
    p.grain.density = 8.f;
    p.grain.grain_size_ms = 100.f;
    p.grain.spray = 0.2f;
    p.fx.delay_on = true;
    p.fx.delay_time = 0.35f;
    p.fx.delay_mix = 0.35f;
  });

  set(8, "TinyGrains", [](Patch& p) {
    p.grain.buffer_id = 1;
    p.grain.density = 45.f;
    p.grain.grain_size_ms = 8.f;
    p.grain.spray = 0.4f;
    p.grain.pitch_spray = 0.2f;
    p.fx.cutoff = 0.9f;
  });

  set(9, "WideStereo", [](Patch& p) {
    p.grain.buffer_id = 5;
    p.grain.pan_spread = 1.f;
    p.grain.density = 18.f;
    p.grain.grain_size_ms = 60.f;
    p.grain.spray = 0.35f;
    p.fx.reverb_mix = 0.3f;
  });

  set(10, "DarkWash", [](Patch& p) {
    p.grain.buffer_id = 4;
    p.grain.position = 0.6f;
    p.grain.density = 14.f;
    p.grain.grain_size_ms = 90.f;
    p.fx.cutoff = 0.35f;
    p.fx.resonance = 0.3f;
    p.fx.reverb_mix = 0.45f;
    p.master_level = 0.75f;
  });

  set(11, "Glass", [](Patch& p) {
    p.grain.buffer_id = 0;
    p.grain.density = 30.f;
    p.grain.grain_size_ms = 22.f;
    p.grain.pitch = 2.f;
    p.grain.pitch_spray = 0.08f;
    p.fx.cutoff = 0.95f;
    p.fx.reverb_mix = 0.25f;
  });

  set(12, "Grit", [](Patch& p) {
    p.grain.buffer_id = 2;
    p.grain.density = 16.f;
    p.grain.grain_size_ms = 40.f;
    p.fx.drive_on = true;
    p.fx.drive = 0.55f;
    p.fx.cutoff = 0.5f;
    p.fx.delay_on = true;
    p.fx.delay_mix = 0.2f;
  });

  set(13, "SlowBloom", [](Patch& p) {
    p.grain.buffer_id = 5;
    p.grain.density = 6.f;
    p.grain.grain_size_ms = 160.f;
    p.env.attack = 0.4f;
    p.env.release = 1.2f;
    p.fx.reverb_mix = 0.5f;
    p.fx.reverb_size = 0.7f;
  });

  set(14, "OctSpray", [](Patch& p) {
    p.grain.buffer_id = 3;
    p.grain.density = 20.f;
    p.grain.pitch_spray = 0.55f;
    p.grain.spray = 0.2f;
    p.grain.grain_size_ms = 35.f;
  });

  set(15, "Machine", [](Patch& p) {
    p.grain.buffer_id = 1;
    p.grain.density = 8.f;
    p.grain.grain_size_ms = 12.f;
    p.grain.spray = 0.02f;
    p.grain.pitch_spray = 0.f;
    p.fx.cutoff = 0.6f;
    p.fx.drive_on = true;
    p.fx.drive = 0.4f;
    p.fx.delay_on = true;
    p.fx.delay_time = 0.15f;
    p.fx.delay_fb = 0.45f;
    p.fx.delay_mix = 0.25f;
    p.fx.reverb_on = false;
  });
}

} // namespace gran
