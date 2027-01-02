// Checks the render tool's scenarios can't make: the pack's own contents, the
// decoder against the reference one, takes that never repeat, and a hand on a
// cymbal. Exits 1 if any fails.
#include <synthkit/engine.h>
#include <synthkit/pack.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>

#include "../third_party/qoa/qoa.h"

#include "Pack.h"
#include "Qoa.h"

namespace {

int failures = 0;
void check(bool ok, const char* what) {
  std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
  failures += !ok;
}

struct Player {
  std::unique_ptr<sk::Engine> engine = sk::makeEngine();
  Player() { engine->prepare(48000, 480); }
  // 10 ms, with at most one event at its start; its level, dB.
  double step(const sk::MidiEvent* e = nullptr) {
    float l[480] = {}, r[480] = {};
    float* out[2] = {l, r};
    engine->process(out, 2, 480, e, e ? 1 : 0, sk::HostTransport{});
    double sum = 0;
    for (int i = 0; i < 480; ++i) {
      const double a = l[i], b = r[i];
      sum += a * a + b * b;
    }
    mono.assign(l, l + 480);
    return 10 * std::log10(sum / 960 + 1e-12);
  }
  std::vector<float> mono;
};

}  // namespace

int main() {
  const sk::Pack pack = sk::pack();
  drums::Library lib;
  check(lib.read(pack), "the pack reads");
  if (lib.kits.empty()) return 1;

  bool all = true;
  for (const auto& kit : lib.kits)
    for (int n = 35; n <= 81; ++n) all = all && kit.keys[n].art >= 0;
  check(all && lib.kits.size() == 5, "every General MIDI drum key, 35 to 81, has a sound in every kit");

  // A loop's places to start from: each plays what playing up to there would.
  bool places = true;
  int loops = 0;
  for (const auto& art : lib.arts) {
    if (!art.loops) continue;
    ++loops;
    const drums::Sample& s = lib.samples[static_cast<std::size_t>(art.first)];
    for (uint32_t f = 1; f < drums::QoaStream::frames(s); f += 7) {
      drums::QoaStream from, through;
      from.open(s, f);
      through.open(s);
      float l, r, l2, r2;
      for (uint32_t i = 0; i < f * 5120; ++i) through.next(l, r);
      for (int i = 0; i < 6000; ++i) {
        from.next(l, r);
        through.next(l2, r2);
        places = places && l == l2 && r == r2;
      }
      places = places && from.done() == through.done();
    }
  }
  check(places && loops == 3, "rolls and stirs can start from any of their places");

  bool same = true;
  for (const auto& s : lib.samples) {
    qoa_desc d;
    short* ref = qoa_decode(s.data, static_cast<int>(s.bytes), &d);
    drums::QoaStream stream;
    stream.open(s);
    same = same && ref && d.samples == s.frames && static_cast<int>(d.channels) == s.channels;
    for (uint32_t i = 0; same && i < s.frames; ++i) {
      float l, r;
      stream.next(l, r);
      const auto at = static_cast<std::size_t>(i) * static_cast<std::size_t>(s.channels);
      same = l * 32768.f == ref[at] && r * 32768.f == ref[at + static_cast<std::size_t>(s.channels) - 1];
    }
    std::free(ref);
  }
  check(same, "every recording decodes exactly as the reference decoder does");

  // A damaged pack is silence, not a crash.
  bool safe = true;
  std::vector<unsigned char> bad(pack.data, pack.data + 60000);
  for (std::size_t cut : {0u, 3u, 31u, 32u, 500u, 12000u, 60000u}) safe = safe && !lib.read({bad.data(), cut});
  drums::Sample half = {pack.data + 40000, 1000, 500000, 2, 0, 1, 0};   // not QOA at all, and far too short
  drums::QoaStream junk;
  junk.open(half);
  for (int i = 0; i < 20000; ++i) { float l, r; junk.next(l, r); safe = safe && std::isfinite(l + r); }
  check(safe, "a damaged pack is refused, and a damaged recording stays inside its data");

  // The same key at the same velocity, over and over: never the same take twice running.
  {
    Player p;
    p.engine->params();
    std::vector<float> before;
    bool repeats = false;
    for (int i = 0; i < 24; ++i) {
      sk::MidiEvent on = sk::NoteOn{37, 0.9f};
      on.input = true;
      p.step(&on);
      std::vector<float> now = p.mono;
      // (Humanise moves the pitch a little, so compare shapes: a repeat correlates almost perfectly.)
      if (!before.empty()) {
        double ab = 0, aa = 0, bb = 0;
        for (std::size_t k = 0; k < 480; ++k) {
          const double a = now[k], b = before[k];
          ab += a * b;
          aa += a * a;
          bb += b * b;
        }
        repeats = repeats || ab / std::sqrt(aa * bb + 1e-20) > 0.998;
      }
      before = now;
      sk::MidiEvent off = sk::NoteOff{37};
      off.input = true;
      p.step(&off);
      for (int k = 0; k < 250; ++k) p.step();
    }
    check(!repeats, "the same take never plays twice running");
  }

  // Poly pressure on a ringing crash: a hand grabs it. Struck again, it rings.
  {
    Player p;
    sk::MidiEvent on = sk::NoteOn{49, 0.9f};
    on.input = true;
    p.step(&on);
    double ringing = 0, grabbed = 0, again = 0;
    for (int i = 0; i < 50; ++i) ringing = p.step();
    sk::MidiEvent hand{};
    hand.type = sk::MidiEvent::Type::PolyPressure;
    hand.note = 49;
    hand.value = 1;
    p.step(&hand);
    for (int i = 0; i < 40; ++i) grabbed = p.step();
    p.step(&on);
    for (int i = 0; i < 50; ++i) again = p.step();
    std::printf("        ringing %.0f dB, grabbed %.0f dB, struck again %.0f dB\n", ringing, grabbed, again);
    check(ringing > -50 && grabbed < ringing - 40 && again > -50, "a hand on a crash stops it, and the next hit rings");
  }
  std::printf(failures ? "FAILED: %d\n" : "OK\n", failures);
  return failures ? 1 : 0;
}
