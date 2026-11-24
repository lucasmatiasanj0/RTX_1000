#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace rtx::dsp
{

/**
 * Stereo Schroeder/Moorer reverb (8 damped combs + 4 all-passes per side, with
 * the classic public-domain "Freeverb" tunings, scaled to the sample rate).
 * Produces the WET signal only; the caller mixes it, which is what Reverb Up /
 * Reverb Down need (they ramp the wet and dry levels independently).
 *
 * Real-time safe after prepare(). Feedback paths flush tiny values to zero so
 * a decayed tail never turns into denormals.
 */
class Reverb
{
public:
    static constexpr int kNumCombs = 8;
    static constexpr int kNumAllPasses = 4;

    void prepare (double sampleRate)
    {
        const double scale = sampleRate / 44100.0;
        constexpr std::array<int, kNumCombs> combTunings { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        constexpr std::array<int, kNumAllPasses> allPassTunings { 556, 441, 341, 225 };
        constexpr int stereoSpread = 23;

        for (int side = 0; side < 2; ++side)
        {
            const int spread = side * stereoSpread;
            for (int i = 0; i < kNumCombs; ++i)
                combs[side][i].prepare (static_cast<std::size_t> ((combTunings[i] + spread) * scale));
            for (int i = 0; i < kNumAllPasses; ++i)
                allPasses[side][i].prepare (static_cast<std::size_t> ((allPassTunings[i] + spread) * scale));
        }

        updateCombs();
        reset();
    }

    void reset() noexcept
    {
        for (auto& side : combs) for (auto& c : side) c.reset();
        for (auto& side : allPasses) for (auto& a : side) a.reset();
    }

    /** 0..1: room size, sets the tail length. */
    void setSize (float size01) noexcept { size = std::clamp (size01, 0.0f, 1.0f); updateCombs(); }
    /** 0..1: high-frequency damping inside the tail (higher = darker). */
    void setDamping (float damp01) noexcept { damping = std::clamp (damp01, 0.0f, 1.0f); updateCombs(); }
    /** 0..1: stereo width of the wet signal. */
    void setWidth (float width01) noexcept { width = std::clamp (width01, 0.0f, 1.0f); }

    float getSize() const noexcept { return size; }

    /** Feed a stereo frame; writes the wet stereo output. */
    void processFrame (float inL, float inR, float& outL, float& outR) noexcept
    {
        const float input = (inL + inR) * kInputGain;
        float l = 0.0f, r = 0.0f;

        for (int i = 0; i < kNumCombs; ++i)
        {
            l += combs[0][i].process (input);
            r += combs[1][i].process (input);
        }
        for (int i = 0; i < kNumAllPasses; ++i)
        {
            l = allPasses[0][i].process (l);
            r = allPasses[1][i].process (r);
        }

        const float wet1 = 0.5f * (1.0f + width);
        const float wet2 = 0.5f * (1.0f - width);
        outL = l * wet1 + r * wet2;
        outR = r * wet1 + l * wet2;
    }

private:
    static constexpr float kInputGain = 0.015f;
    static constexpr float kFlush = 1.0e-15f;

    class Comb
    {
    public:
        void prepare (std::size_t length) { buffer.assign (std::max<std::size_t> (length, 1), 0.0f); pos = 0; }
        void reset() noexcept { std::fill (buffer.begin(), buffer.end(), 0.0f); store = 0.0f; pos = 0; }
        void set (float fb, float damp) noexcept { feedback = fb; damp1 = damp; damp2 = 1.0f - damp; }

        float process (float in) noexcept
        {
            const float out = buffer[pos];
            store = out * damp2 + store * damp1;
            if (std::fabs (store) < kFlush) store = 0.0f;
            float next = in + store * feedback;
            if (std::fabs (next) < kFlush) next = 0.0f;
            buffer[pos] = next;
            if (++pos >= buffer.size()) pos = 0;
            return out;
        }

    private:
        std::vector<float> buffer;
        std::size_t pos = 0;
        float store = 0.0f, feedback = 0.5f, damp1 = 0.2f, damp2 = 0.8f;
    };

    class AllPass
    {
    public:
        void prepare (std::size_t length) { buffer.assign (std::max<std::size_t> (length, 1), 0.0f); pos = 0; }
        void reset() noexcept { std::fill (buffer.begin(), buffer.end(), 0.0f); pos = 0; }

        float process (float in) noexcept
        {
            const float buffered = buffer[pos];
            float next = in + buffered * 0.5f;
            if (std::fabs (next) < kFlush) next = 0.0f;
            buffer[pos] = next;
            if (++pos >= buffer.size()) pos = 0;
            return buffered - in;
        }

    private:
        std::vector<float> buffer;
        std::size_t pos = 0;
    };

    void updateCombs() noexcept
    {
        const float fb = 0.7f + 0.28f * size;   // 0.70 .. 0.98
        const float damp = 0.4f * damping;      // 0 .. 0.4
        for (auto& side : combs)
            for (auto& c : side)
                c.set (fb, damp);
    }

    std::array<std::array<Comb, kNumCombs>, 2> combs;
    std::array<std::array<AllPass, kNumAllPasses>, 2> allPasses;
    float size = 0.5f, damping = 0.5f, width = 1.0f;
};

} // namespace rtx::dsp
