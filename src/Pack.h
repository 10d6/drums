// The sample pack (samples/drums.pack, made by tools/pack/build.py): the
// recordings, grouped into articulations, and which of them each kit plays on
// each key. Read-only and little-endian; nothing is copied out of it.
//
//   header        "DRPK", version 3, articulations, samples, kits, data offset, 0, 0
//   articulation  name[24], first sample, samples, layers, 1 if its samples loop + 2 if wide
//   sample        data offset, bytes, frames, channels (16-bit), layer (16-bit), gain, loudness dB (its layer's)
//   kit           name[24], hats[8]: hi-hat articulations from open to closed (-1: none),
//                 then 128 keys: articulation (16-bit, -1: none), group, choke, level dB, tuning st, pan
//   data          each sample a QOA file (48 kHz), 8-byte aligned
#pragma once

#include <synthkit/synth.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace drums {

enum Group { Kick, Snare, Side, Tom, Hat, Ride, Crash, Hand, Timbale, Bell, Shaker, Other, Roll, Frame, Tabla, kGroups };

template <typename T>
T readAs(const unsigned char* p) {
  T v;
  std::memcpy(&v, p, sizeof v);
  return v;
}

struct Sample {
  const unsigned char* data = nullptr;
  uint32_t bytes = 0, frames = 0;
  int channels = 1, layer = 0;
  float gain = 0, loudness = 0;
};

struct Articulation {
  int first = 0, count = 0, layers = 0;
  bool loops = false;               // a roll or a stir: plays round and round while its key is held
  bool wide = false;                // recorded at one strength: softer hits are made quieter and duller
  std::vector<int> layerStart;      // layers + 1 entries: the samples of each layer
  std::vector<float> loudness;      // per layer, dB, rising
};

struct Key {
  int art = -1;
  int group = Other;
  int choke = 0;                    // keys with the same one (not 0) end each other
  bool foot = false;                // the hi-hat pedal picks which opening it plays
  float gainDb = 0, tune = 0, pan = 0;
};

struct Kit {
  std::vector<int> hats;
  Key keys[128];
};

// The pack's tables, checked once; empty if anything in them is out of place.
struct Library {
  std::vector<Sample> samples;
  std::vector<Articulation> arts;
  std::vector<Kit> kits;

  void clear() { samples.clear(); arts.clear(); kits.clear(); }
  bool read(sk::Pack p) {
    clear();
    if (parse(p)) return true;
    clear();
    return false;
  }

 private:
  static constexpr std::size_t kHead = 32, kArt = 40, kSample = 24, kKit = 24 + 32 + 128 * 16;

  bool parse(sk::Pack p) {
    if (p.size < kHead || std::memcmp(p.data, "DRPK", 4) != 0 || readAs<uint32_t>(p.data + 4) != 3) return false;
    const std::size_t nArts = readAs<uint32_t>(p.data + 8), nSamples = readAs<uint32_t>(p.data + 12), nKits = readAs<uint32_t>(p.data + 16),
                      data = readAs<uint32_t>(p.data + 20);
    if (nArts > 4096 || nSamples > 65536 || nKits > 64 || nKits == 0) return false;
    if (data != kHead + nArts * kArt + nSamples * kSample + nKits * kKit || data > p.size) return false;
    const unsigned char* a = p.data + kHead;
    const unsigned char* s = a + nArts * kArt;
    const unsigned char* k = s + nSamples * kSample;

    for (std::size_t i = 0; i < nSamples; ++i, s += kSample) {
      Sample x;
      const std::size_t at = readAs<uint32_t>(s);
      x.bytes = readAs<uint32_t>(s + 4);
      x.frames = readAs<uint32_t>(s + 8);
      x.channels = readAs<uint16_t>(s + 12);
      x.layer = readAs<uint16_t>(s + 14);
      x.gain = readAs<float>(s + 16);
      x.loudness = readAs<float>(s + 20);
      if (at > p.size - data || x.bytes > p.size - data - at || x.channels < 1 || x.channels > 2) return false;
      if (!(x.gain >= 0 && x.gain < 16) || !(x.loudness > -200 && x.loudness < 20)) return false;
      x.data = p.data + data + at;
      samples.push_back(x);
    }
    for (std::size_t i = 0; i < nArts; ++i, a += kArt) {
      Articulation x;
      const std::size_t first = readAs<uint32_t>(a + 24), count = readAs<uint32_t>(a + 28), layers = readAs<uint32_t>(a + 32);
      if (count == 0 || layers == 0 || layers > count || first > nSamples || count > nSamples - first) return false;
      x.first = static_cast<int>(first);
      x.count = static_cast<int>(count);
      x.layers = static_cast<int>(layers);
      x.loops = (readAs<uint32_t>(a + 36) & 1) != 0;
      x.wide = (readAs<uint32_t>(a + 36) & 2) != 0;
      int layer = -1;
      for (int j = x.first; j < x.first + x.count; ++j) {
        const Sample& y = samples[static_cast<std::size_t>(j)];
        if (y.layer == layer) continue;
        if (y.layer != layer + 1) return false;
        ++layer;
        x.layerStart.push_back(j);
        x.loudness.push_back(y.loudness);
      }
      if (layer + 1 != x.layers) return false;
      x.layerStart.push_back(x.first + x.count);
      arts.push_back(std::move(x));
    }
    for (std::size_t i = 0; i < nKits; ++i) {
      Kit kit;
      for (std::size_t h = 0; h < 8; ++h) {
        const int art = readAs<int32_t>(k + 24 + 4 * h);
        if (art >= static_cast<int>(nArts)) return false;
        if (art >= 0) kit.hats.push_back(art);
      }
      const unsigned char* e = k + 56;
      for (int n = 0; n < 128; ++n, e += 16) {
        Key& key = kit.keys[n];
        key.art = readAs<int16_t>(e);
        if (key.art >= static_cast<int>(nArts) || e[2] >= kGroups) return false;
        key.group = e[2];
        key.choke = e[3] & 127;
        key.foot = (e[3] & 128) != 0;
        key.gainDb = readAs<float>(e + 4);
        key.tune = readAs<float>(e + 8);
        key.pan = readAs<float>(e + 12);
      }
      kits.push_back(std::move(kit));
      k += kKit;
    }
    return true;
  }
};

}  // namespace drums
