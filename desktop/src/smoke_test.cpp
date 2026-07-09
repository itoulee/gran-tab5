// Granular engine smoke test — no audio device required
#include "gran/engine.hpp"
#include "gran/buffers.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static int g_fail = 0;

#define CHECK(cond, msg)                       \
  do {                                         \
    if (!(cond)) {                             \
      std::printf("FAIL: %s\n", msg);          \
      ++g_fail;                                \
    } else {                                   \
      std::printf("ok: %s\n", msg);            \
    }                                          \
  } while (0)

int main() {
  gran::Engine eng;
  CHECK(eng.ok(), "engine allocates bank + presets");
  CHECK(eng.bank().ready, "sample bank ready");
  CHECK(eng.bank().buffer(0) != nullptr, "buffer 0 present");

  // silence when idle
  std::vector<float> buf(256 * 2, 0.f);
  eng.render(buf.data(), 256);
  float peak = eng.last_peak();
  CHECK(peak < 0.001f, "idle is silent");

  eng.note_on(60, 0.9f);
  float max_peak = 0.f;
  int max_grains = 0;
  for (int i = 0; i < 40; ++i) {
    eng.render(buf.data(), 128);
    if (eng.last_peak() > max_peak) max_peak = eng.last_peak();
    int g = eng.active_grain_count();
    if (g > max_grains) max_grains = g;
  }
  CHECK(max_peak > 0.01f, "note_on produces audio");
  CHECK(eng.active_voice_count() >= 1, "voice active");
  CHECK(max_grains >= 1, "grains spawned");

  eng.note_off(60);
  for (int i = 0; i < 200; ++i) eng.render(buf.data(), 128);
  CHECK(eng.active_voice_count() == 0, "voice released after note_off");

  // poly
  eng.note_on(60, 0.8f);
  eng.note_on(64, 0.8f);
  eng.note_on(67, 0.8f);
  eng.render(buf.data(), 128);
  CHECK(eng.active_voice_count() == 3, "poly 3 voices");
  eng.all_notes_off();
  eng.render(buf.data(), 128);
  CHECK(eng.active_voice_count() == 0, "all_notes_off");

  // presets
  eng.load_preset(3);
  CHECK(std::strcmp(eng.patch().name, "Scatter") == 0 || eng.patch().grain.buffer_id == 2,
        "load factory preset");
  eng.patch().grain.density = 40.f;
  eng.save_preset(3);
  eng.load_preset(0);
  eng.load_preset(3);
  CHECK(eng.patch().grain.density > 35.f, "save/load preset density");

  // buffer names
  CHECK(std::strlen(gran::buffer_name(0)) > 0, "buffer_name");

  if (g_fail) {
    std::printf("\n%d failure(s)\n", g_fail);
    return 1;
  }
  std::printf("\nAll smoke checks passed.\n");
  return 0;
}
