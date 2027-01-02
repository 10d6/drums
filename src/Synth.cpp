// Drums: recorded kits, one key per sound (synthkit/API.md; the pack's format
// is in Pack.h). A hit picks a recording by velocity, plays it to its end
// whatever the key does, and is only cut short by a sound it shares a choke
// with (the hi-hat's), a hand on the cymbal (poly pressure) or a full kit. Rolls
// and brush stirs are the exception: they go round while the key is held.
#include <synthkit/synth.h>

#include <array>
#include <cmath>
#include <string>

#include "Pack.h"
#include "Qoa.h"

using namespace sk;
using namespace drums;

namespace {

struct GroupInfo { const char* id; const char* name; };
constexpr GroupInfo kGroupInfo[kGroups] = {
    {"kick", "Kick"}, {"snare", "Snare"}, {"side", "Side-stick"}, {"tom", "Toms"}, {"hat", "Hi-hat"}, {"ride", "Ride"},
    {"crash", "Crashes"}, {"hand", "Hand drums"}, {"timbale", "Timbales"}, {"bell", "Bells & blocks"}, {"shaker", "Shakers"}, {"other", "Other"}, {"roll", "Rolls & stirs"},
    {"frame", "Frame & log drums"}, {"tabla", "Tabla"}};
constexpr float kRollIn = 0.02f, kRollOut = 0.18f;   // seconds: a held sound's start, and its fall when let go

constexpr float kFootClosed = 0.9f;   // the hi-hat pedal: an open hat ends past here

}  // namespace

struct Drums;

struct DrumVoice : Voice {
  explicit DrumVoice(Drums& s) : synth(s) {}
  void prepare(const PrepareInfo& info) override { sampleRate = info.sampleRate; }
  void start(const NoteOn& n, const StartInfo&) override;
  void render(VoiceContext& ctx, Buffer& out) override;
  void release() override { letGo = true; }
  bool active() const override { return sample && (loops || pos < sample->frames) && level > 1e-5f; }

  void pull() {
    for (int c = 0; c < 2; ++c)
      for (int i = 0; i < 3; ++i) tap[c][i] = tap[c][i + 1];
    if (loops && stream.done()) stream.open(*sample);   // its end runs on into its start
    stream.next(tap[0][3], tap[1][3]);
  }
  // A curve through the four frames around the position; exactly the recording when it falls on one.
  float read(int c, float f) const {
    const float* y = tap[c];
    const float a = 0.5f * (y[2] - y[0]), b = y[0] - 2.5f * y[1] + 2 * y[2] - 0.5f * y[3], d = 0.5f * (y[3] - y[0]) + 1.5f * (y[1] - y[2]);
    return ((d * f + b) * f + a) * f + y[1];
  }

  Drums& synth;
  QoaStream stream;
  const Sample* sample = nullptr;
  double sampleRate = 48000;
  float tap[2][4] = {};
  double frac = 0;
  uint32_t pos = 0;
  int group = Other, note = 0;
  bool openHat = false, loops = false, letGo = false;
  float dull = 1, held[2] = {};   // a soft hit on a drum recorded at one strength: a low-pass, 1 is none
  float rise = 1;             // a held sound fading in
  float gain = 0, tune = 0, pan = 0;
  float level = 1;            // the decay control's and a choke's fade
  uint32_t grabs = 0;         // how often this cymbal had been grabbed when it was struck
};

struct Drums : Synth {
  struct GroupParams { Param level, pan, tune, decay; };
  std::array<GroupParams, kGroups> group;
  Param kitParam, velCurve, human, foot;
  Library lib;
  std::vector<int> last;                  // per articulation: the sample played last
  std::array<uint32_t, 128> grabs{};      // per key: poly pressure went down hard
  std::array<bool, 128> grabbed{};
  std::array<int, 256> chokes{};          // per voice: what it was struck with, whatever the kit is now
  int kit = 0;
  float curve = 1, humanise = 0, footDown = 0;   // as the notes of this block start

  void defineParams(ParamBuilder& b) override {
    // In the pack's order (samples/kits.json). New kits go at the end.
    kitParam = b.add("kit").name("Kit").choices({"Rock", "Jazz", "Brushes", "Latin", "World"}).def(0).group("Kit");
    velCurve = b.add("vel.curve").name("Velocity Curve").range(-100, 100).def(0).unit("%").group("Feel");
    human = b.add("human").name("Humanise").range(0, 100).def(30).unit("%").group("Feel");
    foot = b.add("hat.foot").name("Hi-hat Pedal").range(0, 100).def(0).unit("%").smoothing(0).group("Feel").cc(4);
    for (int g = 0; g < kGroups; ++g) {
      const std::string id = kGroupInfo[g].id, name = kGroupInfo[g].name;
      GroupParams& p = group[static_cast<std::size_t>(g)];
      p.level = b.add(id + ".level").name(name + " Level").range(-48, 12).def(0).unit("dB").group(name);
      p.pan = b.add(id + ".pan").name(name + " Pan").range(-1, 1).def(0).group(name);
      p.tune = b.add(id + ".tune").name(name + " Tune").range(-12, 12).def(0).unit("st").group(name);
      p.decay = b.add(id + ".decay").name(name + " Decay").range(0, 100).def(100).unit("%").group(name);
    }
  }

  void prepare(const PrepareInfo&) override {
    lib.read(pack());
    last.assign(lib.arts.size(), -1);
    grabs.fill(0);
    grabbed.fill(false);
    chokes.fill(0);
    kit = 0;
  }

  std::unique_ptr<Voice> makeVoice() override { return std::make_unique<DrumVoice>(*this); }

  const Key* keyFor(int note) const {
    if (lib.kits.empty() || note < 0 || note > 127) return nullptr;
    const Key& k = lib.kits[static_cast<std::size_t>(kit)].keys[note];
    return k.art >= 0 ? &k : nullptr;
  }

  void processEvents(EventContext& ctx) override {
    kit = std::clamp(ctx.choice(kitParam), 0, std::max(0, static_cast<int>(lib.kits.size()) - 1));
    curve = std::exp2(-ctx.get(velCurve) / 50.f);
    humanise = ctx.get(human) / 100.f;
    footDown = ctx.get(foot) / 100.f;
    for (auto& e : ctx.in()) {
      if (e.isCC(4)) footDown = e.value;   // in time for a note in this block
      if (e.type == MidiEvent::Type::PolyPressure && e.note >= 0 && e.note < 128) {
        const auto n = static_cast<std::size_t>(e.note);
        const bool down = e.value > 0.5f;
        if (down && !grabbed[n]) ++grabs[n];
        grabbed[n] = down;
      }
      if (e.isNoteOn() && !keyFor(e.note)) continue;   // nothing on this key
      ctx.out(e);
    }
  }

  int allocateVoice(const NoteOn& n, VoicePool& pool) override {
    using State = VoicePool::State;
    const Key* key = keyFor(n.note);
    int quietest = -1;
    for (int i = 0; i < pool.size(); ++i) {
      const State s = pool.state(i);
      if (s != State::Held && s != State::Released) continue;
      if (key && key->choke && key->choke == chokes[static_cast<std::size_t>(i) % chokes.size()]) pool.fadeOut(i);
      else if (quietest < 0 || pool.level(i) < pool.level(quietest)) quietest = i;
    }
    if (pool.activeCount() >= pool.limit() && quietest >= 0) pool.fadeOut(quietest);
    int v = pool.findFree();
    if (v < 0) v = pool.defaultAllocate(n);
    if (v >= 0) chokes[static_cast<std::size_t>(v) % chokes.size()] = key ? key->choke : 0;
    return v;
  }
};

void DrumVoice::start(const NoteOn& n, const StartInfo&) {
  sample = nullptr;
  note = n.note;
  const Key* key = synth.keyFor(note);
  if (!key) return;
  int artIndex = key->art;
  const auto& hats = synth.lib.kits[static_cast<std::size_t>(synth.kit)].hats;
  if (key->foot && !hats.empty()) {
    // Each opening has its share of the pedal's travel; a key that starts part open closes from there.
    int from = 0;
    for (int i = 0; i < static_cast<int>(hats.size()); ++i) if (hats[static_cast<std::size_t>(i)] == key->art) from = i;
    const int last = static_cast<int>(hats.size()) - 1;
    const int pedal = std::min(last, static_cast<int>(synth.footDown * static_cast<float>(hats.size())));
    artIndex = hats[static_cast<std::size_t>(std::max(from, pedal))];
  }
  const Articulation& art = synth.lib.arts[static_cast<std::size_t>(artIndex)];

  // Where the hit falls among the layers, 0…layers. Its level is that place on
  // the line through the layers' own, so crossing into the next never jumps.
  const float wobble = synth.humanise * 0.05f * rng().bipolar();
  const float place = std::clamp(std::pow(std::clamp(n.vel, 0.f, 1.f), synth.curve) + wobble, 0.f, 1.f) * static_cast<float>(art.layers);
  const int layer = std::clamp(static_cast<int>(place), 0, art.layers - 1);
  const auto& loud = art.loudness;
  const float x = place - 0.5f;   // layers' levels are at their middles
  const int lo = std::clamp(static_cast<int>(std::floor(x)), 0, std::max(0, art.layers - 2));
  const float slope = art.layers > 1 ? loud[static_cast<std::size_t>(lo) + 1] - loud[static_cast<std::size_t>(lo)] : 24.f;
  float target = loud[static_cast<std::size_t>(lo)] + slope * (x - static_cast<float>(lo));
  if (x > static_cast<float>(art.layers - 1)) target = loud.back() + std::min(slope, 3.f) * (x - static_cast<float>(art.layers - 1));
  if (x < 0) target = loud.front() + std::max(slope, 16.f) * x;   // the softest hits fade towards nothing

  dull = 1;
  if (art.wide) {
    const float soft = 1 - place / static_cast<float>(art.layers);
    target = loud.back() - 30 * soft;
    const double cutoff = 1200 * std::exp2(4.0 * (1 - soft));
    dull = static_cast<float>(1 - std::exp(-2 * dsp::kPi * std::min(cutoff, 20000.0) / sampleRate));
    if (soft < 0.05f) dull = 1;
  }

  // Any take of the layer but the one just played.
  const int a = art.layerStart[static_cast<std::size_t>(layer)], count = art.layerStart[static_cast<std::size_t>(layer) + 1] - a;
  int& before = synth.last[static_cast<std::size_t>(artIndex)];
  int pick;
  if (count > 1 && before >= a && before < a + count) {
    pick = a + rng().integer(0, count - 2);
    if (pick >= before) ++pick;
  } else {
    pick = a + rng().integer(0, count - 1);
  }
  before = pick;

  sample = &synth.lib.samples[static_cast<std::size_t>(pick)];
  group = key->group;
  openHat = key->choke != 0 && key->group == Hat && artIndex != hats.back() && !hats.empty();
  gain = sample->gain * dsp::dbToGain(target - loud[static_cast<std::size_t>(layer)] + key->gainDb);
  tune = key->tune + synth.humanise * 0.12f * rng().bipolar();
  pan = key->pan;
  grabs = synth.grabs[static_cast<std::size_t>(note)];
  level = 1;
  loops = art.loops;
  letGo = false;
  rise = loops ? 0.f : 1.f;
  held[0] = held[1] = 0;
  frac = 0;
  pos = 0;
  // A held sound starts somewhere new each time.
  stream.open(*sample, loops ? static_cast<uint32_t>(rng().integer(0, static_cast<int>(QoaStream::frames(*sample)) - 1)) : 0);
  for (auto& c : tap) for (float& t : c) t = 0;
  for (int i = 0; i < 3; ++i) pull();   // the first frame is now tap 1
}

void DrumVoice::render(VoiceContext& ctx, Buffer& out) {
  if (!active()) return;
  const auto& p = synth.group[static_cast<std::size_t>(group)];
  const double step = 48000.0 / sampleRate * std::exp2((tune + ctx.get(p.tune)) / 12.0);

  // How long a fade takes to fall 60 dB, if there is one.
  float seconds = 0;
  const float decay = ctx.get(p.decay);
  if (loops) seconds = letGo ? kRollOut : 0;
  else if (decay < 99.9f) seconds = 0.05f * std::pow(160.f, decay / 100.f);   // 50 ms … 8 s
  const bool cymbal = group == Ride || group == Crash;
  if ((openHat && ctx.get(synth.foot) >= kFootClosed * 100) || (cymbal && synth.grabs[static_cast<std::size_t>(note)] != grabs)) seconds = seconds > 0 ? std::min(seconds, 0.15f) : 0.15f;
  const float fade = seconds > 0 ? static_cast<float>(std::pow(0.001, 1.0 / (seconds * sampleRate))) : 1.f;

  const float riseBy = static_cast<float>(1.0 / (kRollIn * sampleRate));

  const Ramp db = ctx.ramp(p.level), balance = ctx.ramp(p.pan);
  auto sides = [&](float d, float b, float& l, float& r) {
    const float g = gain * (d <= -47.9f ? 0.f : dsp::dbToGain(d)), at = std::clamp(pan + b, -1.f, 1.f);
    const float less = std::cos(std::fabs(at) * 0.5f * static_cast<float>(dsp::kPi));   // as sk.pan: a balance
    l = at > 0 ? g * less : g;
    r = at < 0 ? g * less : g;
  };
  Ramp left{0, 0, out.frames}, right{0, 0, out.frames};
  sides(db.from, balance.from, left.from, right.from);
  sides(db.to, balance.to, left.to, right.to);
  for (int i = 0; i < out.frames && (loops || pos < sample->frames); ++i) {
    const float f = static_cast<float>(frac), g = level * rise;
    float l = read(0, f), r = read(1, f);
    if (dull < 1) {
      l = held[0] += dull * (l - held[0]);
      r = held[1] += dull * (r - held[1]);
    }
    out.add(i, l * left.at(i) * g, r * right.at(i) * g);
    rise = std::min(1.f, rise + riseBy);
    level *= fade;
    for (frac += step; frac >= 1; frac -= 1) { pull(); if (!loops) ++pos; }
  }
}

SK_SYNTH(Drums)
