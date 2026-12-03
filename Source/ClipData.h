#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>
#include <cstdint>

// Shared between the audio thread (writes) and the editor (reads); lock free.
namespace klip
{
constexpr int numCols = 1920;                     // columns of the picture
constexpr int ringSize = 1 << 16;                 // ~1.3 s at 48 kHz
constexpr uint32_t ringMask = (uint32_t) ringSize - 1u;

struct ClipData
{
    std::atomic<float> ring[2][ringSize];         // 0 = before the clipper (after input gain), 1 = after
    std::atomic<uint32_t> write { 0 };
    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<float> colMin[2][numCols];        // bar-synced views: min/max per column, 0 = before, 1 = after
    std::atomic<float> colMax[2][numCols];
    std::atomic<float> meter[4];                  // peak since last read: in L, in R, out L, out R

    ClipData()
    {
        for (auto& ch : ring) for (auto& v : ch) v.store (0.0f);
        for (auto& m : meter) m.store (0.0f);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < numCols; ++i) { colMin[c][i].store (0.0f); colMax[c][i].store (0.0f); }
    }
};

// Cut `ms` out of the ring starting at a rising zero crossing of the "before" signal and reduce both
// signals to min/max pairs per column.
inline void buildColumns (const ClipData& d, double ms, float* preMn, float* preMx, float* postMn, float* postMx)
{
    const double sr = d.sampleRate.load (std::memory_order_relaxed);
    const int64_t Wn = (int64_t) juce::jmax (64.0, ms * 0.001 * sr);
    const int64_t end = (int64_t) d.write.load (std::memory_order_acquire) - 64;

    auto at = [&] (int ch, int64_t i) { return d.ring[ch][(uint32_t) i & ringMask].load (std::memory_order_relaxed); };

    int64_t start = end - Wn;
    float peak = 0.0f;
    for (int64_t i = end - 2 * Wn; i < end; i += 2) peak = juce::jmax (peak, std::abs (at (0, i)));
    const float thr = juce::jmax (1.0e-4f, 0.05f * peak);
    for (int64_t i = end - Wn; i > end - 2 * Wn; --i)
        if (at (0, i - 1) < 0.0f && at (0, i) >= 0.0f)
        {
            float lowest = 0.0f;
            for (int k = 2; k <= 48; ++k) lowest = juce::jmin (lowest, at (0, i - k));
            if (lowest < -thr) { start = i; break; }
        }

    auto value = [&] (int ch, double pos)
    {
        const auto i0 = (int64_t) std::floor (pos);
        const float f = (float) (pos - (double) i0);
        return at (ch, i0) + f * (at (ch, i0 + 1) - at (ch, i0));
    };
    for (int j = 0; j < numCols; ++j)
    {
        const double p0 = (double) start + (double) Wn * (double) j / (double) numCols;
        const double p1 = (double) start + (double) Wn * (double) (j + 1) / (double) numCols;
        for (int ch = 0; ch < 2; ++ch)
        {
            float lo = value (ch, p0), hi = lo;
            const float v1 = value (ch, p1);
            lo = juce::jmin (lo, v1); hi = juce::jmax (hi, v1);
            for (auto i = (int64_t) std::ceil (p0); (double) i < p1; ++i)
            {
                const float v = value (ch, (double) i);
                lo = juce::jmin (lo, v); hi = juce::jmax (hi, v);
            }
            (ch == 0 ? preMn : postMn)[j] = lo;
            (ch == 0 ? preMx : postMx)[j] = hi;
        }
    }
}
}
