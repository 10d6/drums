// Plays a QOA file (qoaformat.org) as it goes: 20 frames at a time, whole
// numbers only, so every build decodes the same. Never reads past the data.
#pragma once

#include <algorithm>
#include <cstdint>

#include "Pack.h"

namespace drums {

// What each 3-bit residual stands for, by scale factor.
struct QoaSteps {
  int v[16][8];
  constexpr QoaSteps() : v() {
    constexpr int scale[16] = {1, 7, 21, 45, 84, 138, 211, 304, 421, 562, 731, 928, 1157, 1419, 1715, 2048};
    constexpr int quarters[4] = {3, 10, 18, 28};   // 0.75, 2.5, 4.5, 7
    for (int s = 0; s < 16; ++s)
      for (int q = 0; q < 4; ++q) {
        const int x = (scale[s] * quarters[q] + 2) / 4;   // rounded, halves away from 0
        v[s][2 * q] = x;
        v[s][2 * q + 1] = -x;
      }
  }
};
inline constexpr QoaSteps kQoaSteps{};

class QoaStream {
 public:
  // From the start, or from one of its frames() places (each stands alone).
  void open(const Sample& s, uint32_t frame = 0) {
    p_ = s.data;
    end_ = s.data + s.bytes;
    channels_ = s.channels;
    left_ = s.frames;
    inFrame_ = 0;
    at_ = have_ = 0;
    if (s.bytes >= 8) p_ += 8; else left_ = 0;   // the file header: its facts are in the pack's table
    const std::size_t skip = static_cast<std::size_t>(frame) * static_cast<std::size_t>(8 + 16 * channels_ + 8 * 256 * channels_);
    if (frame > 0 && frame < frames(s) && skip < s.bytes) {
      p_ += skip;
      left_ -= frame * static_cast<uint32_t>(kFrame);
    }
  }

  // The next frame (a mono one on both sides), -1…1; silence after the end.
  void next(float& l, float& r) {
    if (at_ >= have_) decode();
    if (at_ >= have_) { l = r = 0; return; }
    l = static_cast<float>(out_[0][at_]) * (1.f / 32768.f);
    r = static_cast<float>(out_[channels_ - 1][at_]) * (1.f / 32768.f);
    ++at_;
  }

  static uint32_t frames(const Sample& s) { return (s.frames + kFrame - 1) / kFrame; }
  bool done() const { return at_ >= have_ && left_ == 0; }

 private:
  static constexpr int kSlice = 20, kFrame = 256 * kSlice;

  static uint64_t word(const unsigned char* p) {   // big-endian
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = v << 8 | p[i];
    return v;
  }


  void decode() {
    at_ = have_ = 0;
    if (left_ == 0) return;
    if (inFrame_ == 0) {   // a new frame: its header, then each channel's predictor
      const std::ptrdiff_t need = 8 + 16 * channels_;
      if (end_ - p_ < need) { left_ = 0; return; }
      p_ += 8;
      for (int c = 0; c < channels_; ++c, p_ += 16) {
        const uint64_t h = word(p_), w = word(p_ + 8);
        for (int i = 0; i < 4; ++i) {
          history_[c][i] = static_cast<int16_t>(h >> (48 - 16 * i));
          weights_[c][i] = static_cast<int16_t>(w >> (48 - 16 * i));
        }
      }
      inFrame_ = kFrame;
    }
    if (end_ - p_ < 8 * channels_) { left_ = 0; return; }
    for (int c = 0; c < channels_; ++c, p_ += 8) {
      uint64_t slice = word(p_);
      const int* step = kQoaSteps.v[slice >> 60];
      int* h = history_[c];
      int* w = weights_[c];
      slice <<= 4;
      for (int i = 0; i < kSlice; ++i, slice <<= 3) {
        const int residual = step[slice >> 61];
        const int guess = static_cast<int>(static_cast<unsigned>(h[0]) * static_cast<unsigned>(w[0]) + static_cast<unsigned>(h[1]) * static_cast<unsigned>(w[1]) +
                                           static_cast<unsigned>(h[2]) * static_cast<unsigned>(w[2]) + static_cast<unsigned>(h[3]) * static_cast<unsigned>(w[3])) >> 13;
        const int x = std::clamp(guess + residual, -32768, 32767);
        const int delta = residual >> 4;
        for (int k = 0; k < 4; ++k) w[k] += h[k] < 0 ? -delta : delta;
        h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = x;
        out_[c][i] = x;
      }
    }
    have_ = static_cast<int>(std::min<uint32_t>(kSlice, left_));
    left_ -= static_cast<uint32_t>(have_);
    inFrame_ -= kSlice;
  }

  const unsigned char* p_ = nullptr;
  const unsigned char* end_ = nullptr;
  int channels_ = 1, inFrame_ = 0, at_ = 0, have_ = 0;
  uint32_t left_ = 0;
  int history_[2][4] = {}, weights_[2][4] = {};
  int out_[2][kSlice] = {};
};

}  // namespace drums
