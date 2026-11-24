#pragma once

#include "../dsp/Biquad.h"
#include "../dsp/SmoothedValue.h"
#include "../engine/FxSection.h"

#include <array>
#include <atomic>
#include <vector>

namespace rtx::fx
{

/**
 * X-Pad FX (blueprint section 8).
 *
 * Pick a source, then hold the X-Pad strip: the strip position sets the roll
 * speed (1/1 .. 1/16 beat) and, while held, the source repeats locked to the
 * clock's beat grid.
 *
 *   Kick / Snare / Clap / Hi-Hat : drum one-shots mixed on top of the music.
 *                                  Built-in sounds are synthesised in code
 *                                  (original), and can be replaced per slot.
 *   Beat Repeat                  : the incoming music itself is captured and
 *                                  stuttered at the roll length.
 *
 * Quantize on: the roll starts on the next grid line of the chosen division.
 * Quantize off: it starts at the touch and repeats from there.
 *
 * With nothing held and no sound still ringing, the audio is untouched
 * (bit-identical).
 */
class XPadFx final : public FxSection
{
public:
    enum Source { kick = 0, snare = 1, clap = 2, hiHat = 3, beatRepeat = 4 };

    static constexpr int kNumSounds = 4;
    static constexpr int kNumSources = 5;
    static constexpr int kMaxVoices = 8;
    static constexpr int kNumDivisions = 5;

    static constexpr std::array<const char*, kNumSources> sourceNames { "Kick", "Snare", "Clap", "Hi-Hat", "Beat Repeat" };
    static constexpr std::array<double, kNumDivisions> rollDivisions { 1.0, 0.5, 0.25, 0.125, 0.0625 };
    static constexpr std::array<const char*, kNumDivisions> rollNames { "1/1", "1/2", "1/4", "1/8", "1/16" };

    /** Synthesise one of the built-in sounds at the given sample rate (not real-time safe). */
    static std::vector<float> synthesise (int sound, double sampleRate);

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples, const dsp::Clock&) noexcept override;

    // [audio] setters
    void setEnabled (bool on) noexcept { enabled = on; }
    void setSource (int index) noexcept;
    void setQuantize (bool on) noexcept { quantize = on; }
    void setSoundLevel (int slot, float gain) noexcept;
    void setSoundPitch (int slot, float semitones) noexcept;
    /** 0 = very short, 1 = the sample's natural length. */
    void setSoundDecay (int slot, float decay01) noexcept;
    /** Low-pass amount: 1 = open (off), 0 = darkest. */
    void setSoundFilter (int slot, float open01) noexcept;

    // any thread: the strip. divisionIndex 0..4 while held, -1 when released.
    void touch (int divisionIndex) noexcept { touchState.store (divisionIndex, std::memory_order_relaxed); }

    /**
     * Replace a slot's sample with mono data at the engine sample rate.
     * Not real-time safe: call while audio is stopped (step 11 adds safe loading).
     */
    void setSample (int slot, std::vector<float> data);
    const std::vector<float>& getSample (int slot) const { return samples[static_cast<std::size_t> (slot)]; }

    /** For the UI: the division currently rolling (-1 none). */
    int getDisplayedDivision() const noexcept { return displayedDivision.load (std::memory_order_relaxed); }

private:
    struct Voice
    {
        bool active = false;
        int slot = 0;
        double pos = 0.0, rate = 1.0;
        float env = 1.0f, envCoeff = 1.0f;
        int fadeRemaining = 0; // > 0 while being stolen
        unsigned age = 0;
    };

    struct SoundSettings
    {
        float level = 0.8f;
        float semitones = 0.0f;
        float decay = 1.0f;
        float filterOpen = 1.0f;
    };

    void startRoll (int division, double beatNow) noexcept;
    void trigger (int slot) noexcept;
    float renderDrums() noexcept;
    void startRepeat() noexcept;
    float readRepeat (const std::vector<float>& buf, std::size_t pos) const noexcept;

    double sampleRate = 48000.0;
    bool enabled = true;
    bool quantize = true;
    int source = kick;
    int pendingSource = kick;

    std::array<std::vector<float>, kNumSounds> samples;
    std::array<bool, kNumSounds> customSample { false, false, false, false };
    std::array<SoundSettings, kNumSounds> sounds;
    std::array<dsp::Biquad, kNumSounds> slotFilters;
    std::array<float, kNumSounds> slotBus {};

    std::array<Voice, kMaxVoices> voices;
    unsigned voiceCounter = 0;
    int stealFadeSamples = 64;

    // Roll scheduler
    int heldDivision = -1;  // -1 = not held
    double nextHitBeat = 0.0;
    bool rolling = false;

    // Beat repeat
    std::vector<float> captureL, captureR;
    bool repeatArmed = false;   // waiting for the quantized start
    bool repeating = false;
    std::size_t captured = 0;   // samples captured so far
    std::size_t sliceLen = 0;
    std::size_t repeatTime = 0; // samples since repeat start
    int fadeLen = 64;
    dsp::SmoothedValue repeatMix { 0.0f };

    std::atomic<int> touchState { -1 };
    std::atomic<int> displayedDivision { -1 };
};

} // namespace rtx::fx
