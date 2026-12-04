#include "IsolateFx.h"

#include <algorithm>
#include <cmath>

namespace rtx::fx
{

namespace
{
constexpr double kDefaultLowHz = 250.0;
constexpr double kDefaultHighHz = 2500.0;
} // namespace

float IsolateFx::dbToGain (float db) noexcept
{
    return db <= kKillDb ? 0.0f : std::pow (10.0f, std::min (db, kMaxDb) / 20.0f);
}

void IsolateFx::prepare (double newSampleRate, int, int)
{
    sampleRate = newSampleRate;

    for (auto& s : splitters)
        s.prepare (sampleRate, kDefaultLowHz, kDefaultHighHz);

    for (int b = 0; b < kNumBands; ++b)
    {
        bandGain[static_cast<std::size_t> (b)].prepare (sampleRate, kSmoothingSeconds);
        bandFxAmount[static_cast<std::size_t> (b)].prepare (sampleRate, kSmoothingSeconds);
        auto& g = gates[static_cast<std::size_t> (b)];
        g.prepare (sampleRate);
        g.setTimes (1.0f, 20.0f, 60.0f);
    }

    wet.prepare (sampleRate, kSmoothingSeconds);
    transCoeff = static_cast<float> (std::exp (-1.0 / (0.0015 * sampleRate))); // 1.5 ms edges

    reset();
}

void IsolateFx::reset() noexcept
{
    for (auto& s : splitters)
        s.reset();
    for (auto& g : gates)
        g.reset();
    for (auto& v : bandGain)
        v.snapToTarget();
    for (auto& v : bandFxAmount)
        v.snapToTarget();
    activeEffect = pendingEffect;
    transGain = 1.0f;
    wet.snapToTarget();
}

void IsolateFx::setBandLevelDb (int band, float db) noexcept
{
    // Within 0.05 dB of zero counts as exactly 0 dB, so knobs and MIDI controllers whose
    // centre lands a hair off zero (skewed ranges, float rounding) still give a bit-identical pass.
    const float snapped = std::fabs (db) < 0.05f ? 0.0f : db;
    bandLevelDb[static_cast<std::size_t> (std::clamp (band, 0, kNumBands - 1))] = std::clamp (snapped, kKillDb, kMaxDb);
}

void IsolateFx::setEffect (int index) noexcept
{
    pendingEffect = static_cast<Effect> (std::clamp (index, 0, kNumEffects - 1));
}

void IsolateFx::setAmount (float bipolar) noexcept
{
    amount = std::clamp (bipolar, -1.0f, 1.0f);
}

void IsolateFx::setCrossovers (double lowHz, double highHz) noexcept
{
    const double lo = std::clamp (lowHz, 40.0, 1000.0);
    const double hi = std::clamp (highHz, lo * 1.5, 12000.0);
    for (auto& s : splitters)
        s.setFrequencies (lo, hi);
}

float IsolateFx::effectAmountFor (int band) const noexcept
{
    return enabled && bandSelected[static_cast<std::size_t> (band)] ? amount : 0.0f;
}

float IsolateFx::applyEffect (int band, float x, float a, float transGainNow) noexcept
{
    const float mag = std::fabs (a);

    switch (activeEffect)
    {
        case Effect::cutAdd:
            // Linear gain 1 + a: -1 -> silence, 0 -> unity, +1 -> x2 (+6 dB).
            return x * (1.0f + a);

        case Effect::trans:
            return x * (1.0f + mag * (transGainNow - 1.0f));

        case Effect::gate:
        {
            // The gate itself was clocked once per frame in process(); blend it in with depth.
            const float g = gates[static_cast<std::size_t> (band)].getGain();
            return x * (1.0f + std::min (1.0f, mag * 5.0f) * (g - 1.0f));
        }

        case Effect::drive:
        {
            const float k = 1.0f + 15.0f * mag;
            const float driven = std::tanh (k * x) / k * (1.0f + 3.0f * mag);
            return x + mag * (driven - x);
        }
    }
    return x;
}

void IsolateFx::process (float* const* channels, int numChannels, int numSamples, const dsp::Clock& clock) noexcept
{
    // ---- targets for this block
    bool anyEffect = false;
    bool allUnity = true;

    // Effect change while engaged: ramp effect amounts to zero, swap, ramp back.
    bool settledAtZero = true;
    for (const auto& v : bandFxAmount)
        settledAtZero = settledAtZero && v.getCurrent() == 0.0f && ! v.isSmoothing();
    if (pendingEffect != activeEffect && settledAtZero)
    {
        activeEffect = pendingEffect;
        for (auto& g : gates)
            g.reset();
    }
    const bool switching = pendingEffect != activeEffect;

    for (int b = 0; b < kNumBands; ++b)
    {
        const auto i = static_cast<std::size_t> (b);
        const float level = enabled ? dbToGain (bandLevelDb[i]) : 1.0f;
        const float fxAmount = pendingEffect != activeEffect ? 0.0f : effectAmountFor (b);

        bandGain[i].setTarget (level);
        bandFxAmount[i].setTarget (fxAmount);

        allUnity = allUnity && level == 1.0f;
        anyEffect = anyEffect || fxAmount != 0.0f || bandFxAmount[i].getCurrent() != 0.0f;
    }

    const bool wantNeutral = allUnity && ! anyEffect && ! switching;
    wet.setTarget (wantNeutral ? 0.0f : 1.0f);

    if (activeEffect == Effect::gate)
    {
        const float threshold = -60.0f + 50.0f * std::fabs (amount);
        for (auto& g : gates)
            g.setThresholdDb (threshold);
    }

    float* l = channels[0];
    float* r = numChannels > 1 ? channels[1] : nullptr;

    neutral = wantNeutral && ! wet.isSmoothing() && wet.getCurrent() == 0.0f;

    if (neutral)
    {
        // Untouched output; keep the crossovers' state warm on a scratch copy so
        // engaging later starts without a filter transient. Gains settle too.
        for (int i = 0; i < numSamples; ++i)
        {
            float lo, mi, hi;
            splitters[0].processSample (l[i], lo, mi, hi);
            if (r != nullptr)
                splitters[1].processSample (r[i], lo, mi, hi);
        }
        for (auto& v : bandGain) v.skip (numSamples);
        for (auto& v : bandFxAmount) v.skip (numSamples);
        return;
    }

    const double samplesPerBeat = clock.samplesPerBeat();
    const double beat0 = clock.getBeatPosition();

    for (int i = 0; i < numSamples; ++i)
    {
        // Trans: square chop locked to the beat grid, with short smoothed edges.
        const double pos = (beat0 + i / samplesPerBeat) / transBeats;
        const bool firstHalf = (pos - std::floor (pos)) < 0.5;
        const bool open = amount >= 0.0f ? firstHalf : ! firstHalf;
        const float transTarget = open ? 1.0f : 0.0f;
        transGain = transTarget + transCoeff * (transGain - transTarget);

        float bandsL[kNumBands], bandsR[kNumBands];
        splitters[0].processSample (l[i], bandsL[0], bandsL[1], bandsL[2]);
        if (r != nullptr)
            splitters[1].processSample (r[i], bandsR[0], bandsR[1], bandsR[2]);
        else
            std::copy (bandsL, bandsL + kNumBands, bandsR);

        float outL = 0.0f, outR = 0.0f;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto bi = static_cast<std::size_t> (b);
            const float g = bandGain[bi].getNext();
            const float a = bandFxAmount[bi].getNext();

            float sl = bandsL[b], sr = bandsR[b];
            if (activeEffect == Effect::gate)
                gates[bi].processFrame (std::max (std::fabs (sl), std::fabs (sr)));

            if (a != 0.0f)
            {
                sl = applyEffect (b, sl, a, transGain);
                sr = applyEffect (b, sr, a, transGain);
            }
            outL += g * sl;
            outR += g * sr;
        }

        const float w = wet.getNext();
        l[i] += w * (outL - l[i]);
        if (r != nullptr)
            r[i] += w * (outR - r[i]);
    }
}

} // namespace rtx::fx
