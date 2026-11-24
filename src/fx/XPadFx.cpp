#include "XPadFx.h"

#include "../dsp/Noise.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rtx::fx
{

namespace
{
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kBeatEpsilon = 1.0e-9;
constexpr double kMaxRepeatSeconds = 2.0;   // longest slice: 1 beat at 70 BPM is 0.86 s
constexpr int kVoicePool = XPadFx::kMaxVoices + 2; // headroom for voices fading out after a steal

/** Peak-normalise and fade the last few ms so a sample never ends on a click. */
void finish (std::vector<float>& x, double sampleRate, float peakTarget)
{
    float peak = 0.0f;
    for (float v : x)
        peak = std::max (peak, std::fabs (v));
    if (peak > 0.0f)
        for (auto& v : x)
            v *= peakTarget / peak;

    const auto fade = std::min (x.size(), static_cast<std::size_t> (sampleRate * 0.003));
    for (std::size_t i = 0; i < fade; ++i)
        x[x.size() - 1 - i] *= static_cast<float> (i) / static_cast<float> (fade);
}
} // namespace

// ======================================================================== Built-in sounds

std::vector<float> XPadFx::synthesise (int sound, double fs)
{
    dsp::NoiseGenerator noise (0x51ed2701u + static_cast<std::uint32_t> (sound));
    auto len = [fs] (double seconds) { return static_cast<std::size_t> (seconds * fs); };
    std::vector<float> x;

    switch (sound)
    {
        case kick:
        {
            // Sine with a fast downward pitch sweep plus a short click.
            x.resize (len (0.45));
            dsp::Biquad clickHp;
            clickHp.setCoefficients (dsp::BiquadCoefficients::highPass (fs, 2000.0, 0.7));
            double phase = 0.0;
            for (std::size_t i = 0; i < x.size(); ++i)
            {
                const double t = static_cast<double> (i) / fs;
                const double freq = 48.0 + 115.0 * std::exp (-t / 0.035);
                phase += kTwoPi * freq / fs;
                const double body = std::sin (phase) * std::exp (-t / 0.16);
                const double click = clickHp.processSample (noise.next()) * std::exp (-t / 0.002) * 0.35;
                x[i] = static_cast<float> (body + click);
            }
            finish (x, fs, 0.95f);
            break;
        }

        case snare:
        {
            // Two decaying tones for the shell plus high-passed noise for the wires.
            x.resize (len (0.30));
            dsp::Biquad wires;
            wires.setCoefficients (dsp::BiquadCoefficients::highPass (fs, 1200.0, 0.7));
            for (std::size_t i = 0; i < x.size(); ++i)
            {
                const double t = static_cast<double> (i) / fs;
                const double shell = (0.55 * std::sin (kTwoPi * 185.0 * t) + 0.30 * std::sin (kTwoPi * 330.0 * t))
                                   * std::exp (-t / 0.05);
                const double snap = wires.processSample (noise.next()) * std::exp (-t / 0.11);
                x[i] = static_cast<float> (shell + 0.9 * snap);
            }
            finish (x, fs, 0.9f);
            break;
        }

        case clap:
        {
            // Band-passed noise: three quick hand hits, then a short room tail.
            x.resize (len (0.45));
            dsp::Biquad band;
            band.setCoefficients (dsp::BiquadCoefficients::bandPass (fs, 1100.0, 1.2));
            constexpr double hits[] = { 0.0, 0.011, 0.022 };
            for (std::size_t i = 0; i < x.size(); ++i)
            {
                const double t = static_cast<double> (i) / fs;
                double env = 0.0;
                for (double h : hits)
                    if (t >= h)
                        env += std::exp (-(t - h) / 0.006);
                if (t >= 0.031)
                    env += 0.8 * std::exp (-(t - 0.031) / 0.09);
                x[i] = static_cast<float> (band.processSample (noise.next()) * env);
            }
            finish (x, fs, 0.9f);
            break;
        }

        case hiHat:
        default:
        {
            // Bright noise, steep high-pass, very short decay.
            x.resize (len (0.18));
            dsp::Biquad hp1, hp2;
            const auto c = dsp::BiquadCoefficients::highPass (fs, 7000.0, 0.7);
            hp1.setCoefficients (c);
            hp2.setCoefficients (c);
            for (std::size_t i = 0; i < x.size(); ++i)
            {
                const double t = static_cast<double> (i) / fs;
                x[i] = static_cast<float> (hp2.processSample (hp1.processSample (noise.next())) * std::exp (-t / 0.035));
            }
            finish (x, fs, 0.8f);
            break;
        }
    }

    return x;
}

// ======================================================================== Setup

void XPadFx::prepare (double newSampleRate, int, int)
{
    sampleRate = newSampleRate;

    for (int s = 0; s < kNumSounds; ++s)
        if (! customSample[static_cast<std::size_t> (s)])
            samples[static_cast<std::size_t> (s)] = synthesise (s, sampleRate);

    const auto capacity = static_cast<std::size_t> (sampleRate * kMaxRepeatSeconds);
    captureL.assign (capacity, 0.0f);
    captureR.assign (capacity, 0.0f);

    stealFadeSamples = std::max (1, static_cast<int> (sampleRate * 0.0015));
    fadeLen = std::max (8, static_cast<int> (sampleRate * 0.002));
    repeatMix.prepare (sampleRate, 0.005);

    reset();
}

void XPadFx::reset() noexcept
{
    for (auto& v : voices)
        v.active = false;
    for (auto& f : slotFilters)
        f.reset();

    source = pendingSource;
    heldDivision = -1;
    rolling = false;
    repeatArmed = false;
    repeating = false;
    captured = 0;
    repeatTime = 0;
    repeatMix.setImmediate (0.0f);
}

void XPadFx::setSource (int index) noexcept { pendingSource = std::clamp (index, 0, kNumSources - 1); }

void XPadFx::setSoundLevel (int slot, float gain) noexcept
{
    sounds[static_cast<std::size_t> (std::clamp (slot, 0, kNumSounds - 1))].level = std::clamp (gain, 0.0f, 2.0f);
}

void XPadFx::setSoundPitch (int slot, float semitones) noexcept
{
    sounds[static_cast<std::size_t> (std::clamp (slot, 0, kNumSounds - 1))].semitones = std::clamp (semitones, -12.0f, 12.0f);
}

void XPadFx::setSoundDecay (int slot, float decay01) noexcept
{
    sounds[static_cast<std::size_t> (std::clamp (slot, 0, kNumSounds - 1))].decay = std::clamp (decay01, 0.0f, 1.0f);
}

void XPadFx::setSoundFilter (int slot, float open01) noexcept
{
    sounds[static_cast<std::size_t> (std::clamp (slot, 0, kNumSounds - 1))].filterOpen = std::clamp (open01, 0.0f, 1.0f);
}

void XPadFx::setSample (int slot, std::vector<float> data)
{
    const auto s = static_cast<std::size_t> (std::clamp (slot, 0, kNumSounds - 1));
    customSample[s] = ! data.empty();
    samples[s] = data.empty() ? synthesise (static_cast<int> (s), sampleRate) : std::move (data);
    for (auto& v : voices)
        if (v.slot == static_cast<int> (s))
            v.active = false;
}

// ======================================================================== Drums

void XPadFx::trigger (int slot) noexcept
{
    const auto s = static_cast<std::size_t> (slot);
    if (samples[s].size() < 2)
        return;

    // Keep at most kMaxVoices sounding; the oldest beyond that fades out quickly.
    int sounding = 0;
    Voice* oldest = nullptr;
    for (auto& v : voices)
        if (v.active && v.fadeRemaining == 0)
        {
            ++sounding;
            if (oldest == nullptr || v.age < oldest->age)
                oldest = &v;
        }
    if (sounding >= kMaxVoices && oldest != nullptr)
        oldest->fadeRemaining = stealFadeSamples;

    Voice* target = nullptr;
    for (auto& v : voices)
        if (! v.active) { target = &v; break; }
    if (target == nullptr) // every slot busy fading: take the oldest outright
    {
        target = &voices[0];
        for (auto& v : voices)
            if (v.age < target->age)
                target = &v;
    }

    const auto& set = sounds[s];
    target->active = true;
    target->slot = slot;
    target->pos = 0.0;
    target->rate = std::pow (2.0, set.semitones / 12.0);
    target->env = 1.0f;
    target->envCoeff = set.decay >= 0.999f
                           ? 1.0f
                           : static_cast<float> (std::exp (-1.0 / ((0.015 + 1.0 * set.decay * set.decay) * sampleRate)));
    target->fadeRemaining = 0;
    target->age = ++voiceCounter;
}

float XPadFx::renderDrums() noexcept
{
    slotBus.fill (0.0f);

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        const auto& data = samples[static_cast<std::size_t> (v.slot)];
        const auto idx = static_cast<std::size_t> (v.pos);
        if (idx + 1 >= data.size())
        {
            v.active = false;
            continue;
        }

        const auto frac = static_cast<float> (v.pos - static_cast<double> (idx));
        float s = data[idx] + frac * (data[idx + 1] - data[idx]);
        s *= v.env;

        if (v.fadeRemaining > 0)
        {
            s *= static_cast<float> (v.fadeRemaining) / static_cast<float> (stealFadeSamples);
            if (--v.fadeRemaining == 0)
                v.active = false;
        }

        slotBus[static_cast<std::size_t> (v.slot)] += s;
        v.pos += v.rate;
        v.env *= v.envCoeff;
        if (v.env < 1.0e-4f)
            v.active = false;
    }

    float out = 0.0f;
    for (int s = 0; s < kNumSounds; ++s)
    {
        const auto i = static_cast<std::size_t> (s);
        const float bus = sounds[i].filterOpen >= 0.999f ? slotBus[i] : slotFilters[i].processSample (slotBus[i]);
        out += sounds[i].level * bus;
    }
    return out;
}

// ======================================================================== Beat repeat

void XPadFx::startRepeat() noexcept
{
    repeating = true;
    captured = 0;
    repeatTime = 0;
    repeatMix.setTarget (1.0f);
}

float XPadFx::readRepeat (const std::vector<float>& buf, std::size_t pos) const noexcept
{
    // Cross-fade each loop start against what followed the slice, so the wrap is seamless.
    const auto fade = static_cast<std::size_t> (fadeLen);
    if (pos < fade && sliceLen + pos < captured)
    {
        const float t = static_cast<float> (pos) / static_cast<float> (fade);
        return buf[pos] * t + buf[sliceLen + pos] * (1.0f - t);
    }
    return buf[pos];
}

// ======================================================================== Scheduling

void XPadFx::startRoll (int division, double beatNow) noexcept
{
    const double div = rollDivisions[static_cast<std::size_t> (division)];

    if (quantize)
    {
        // Next grid line; a touch just after a line (a late press) still lands on it.
        // (Setting nextHitBeat to that line fires now and keeps later hits on the grid.)
        const double tolerance = std::min (0.02, div * 0.25);
        const double lastLine = std::floor (beatNow / div + kBeatEpsilon) * div;
        nextHitBeat = beatNow - lastLine <= tolerance ? lastLine : lastLine + div;
    }
    else
    {
        nextHitBeat = beatNow;
    }

    rolling = true;
    repeatArmed = source == beatRepeat;
}

void XPadFx::process (float* const* channels, int numChannels, int numSamples, const dsp::Clock& clock) noexcept
{
    const double spb = clock.samplesPerBeat();
    const double beat0 = clock.getBeatPosition();

    // Source changes apply between rolls, never in the middle of one.
    if (pendingSource != source && heldDivision < 0)
        source = pendingSource;

    // Filter settings (cheap; once per block).
    for (int s = 0; s < kNumSounds; ++s)
    {
        const auto i = static_cast<std::size_t> (s);
        const double cutoff = 200.0 * std::pow (100.0, static_cast<double> (sounds[i].filterOpen));
        slotFilters[i].setCoefficients (dsp::BiquadCoefficients::lowPass (sampleRate, cutoff, 0.7071));
    }

    // ---- strip
    const int touched = enabled ? touchState.load (std::memory_order_relaxed) : -1;
    if (touched != heldDivision)
    {
        if (touched < 0)
        {
            rolling = false;
            repeatArmed = false;
            repeatMix.setTarget (0.0f);
        }
        else if (heldDivision < 0)
        {
            startRoll (touched, beat0);
        }
        else
        {
            // Speed change while held.
            const double div = rollDivisions[static_cast<std::size_t> (touched)];
            if (source == beatRepeat && repeating)
            {
                const auto wanted = static_cast<std::size_t> (std::lround (div * spb));
                const auto limit = captured > static_cast<std::size_t> (fadeLen) ? captured - static_cast<std::size_t> (fadeLen) : 0;
                const auto newLen = std::clamp (wanted, static_cast<std::size_t> (2 * fadeLen), std::max (limit, static_cast<std::size_t> (2 * fadeLen)));
                if (newLen != sliceLen && repeatTime >= sliceLen)
                    repeatTime = sliceLen + ((repeatTime - sliceLen) % newLen); // keep looping from inside the new slice
                sliceLen = newLen;
            }
            else if (rolling)
            {
                const double tolerance = kBeatEpsilon;
                nextHitBeat = quantize ? (std::floor (beat0 / div + tolerance) + 1.0) * div : beat0 + div;
            }
        }
        heldDivision = touched;
    }
    displayedDivision.store (heldDivision, std::memory_order_relaxed);

    bool anyVoice = false;
    for (const auto& v : voices)
        anyVoice = anyVoice || v.active;

    if (! anyVoice && ! rolling && ! repeating && ! repeatArmed)
        return; // untouched

    float* l = channels[0];
    float* r = numChannels > 1 ? channels[1] : nullptr;
    const double div = heldDivision >= 0 ? rollDivisions[static_cast<std::size_t> (heldDivision)] : 1.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const double beatNow = beat0 + static_cast<double> (i) / spb;

        // An external clock (Link) can jump when the DJ seeks or loads a track:
        // carry on from the next grid line instead of firing a burst to catch up
        // (or a double hit right after the last one).
        if (rolling && source != beatRepeat
            && (beatNow - nextHitBeat > div || nextHitBeat - beatNow > 2.0 * div))
            nextHitBeat = (std::floor (beatNow / div + kBeatEpsilon) + 1.0) * div;

        if (rolling && beatNow >= nextHitBeat - kBeatEpsilon)
        {
            if (source == beatRepeat)
            {
                if (repeatArmed)
                {
                    sliceLen = std::clamp (static_cast<std::size_t> (std::lround (div * spb)),
                                           static_cast<std::size_t> (2 * fadeLen),
                                           captureL.size() - static_cast<std::size_t> (fadeLen));
                    startRepeat();
                    repeatArmed = false;
                }
                rolling = false; // the loop runs by itself from here
            }
            else
            {
                trigger (source);
                nextHitBeat += div;
            }
        }

        const float drums = renderDrums();

        float outL = l[i];
        float outR = r != nullptr ? r[i] : 0.0f;

        if (repeating)
        {
            if (captured < captureL.size())
            {
                captureL[captured] = outL;
                captureR[captured] = outR;
                ++captured;
            }

            float repL = outL, repR = outR;
            if (repeatTime >= sliceLen)
            {
                const auto pos = (repeatTime - sliceLen) % sliceLen;
                repL = readRepeat (captureL, pos);
                repR = readRepeat (captureR, pos);
            }
            ++repeatTime;

            // Fully engaged: output the loop itself (a + 1 * (b - a) is not always exactly b).
            const float m = repeatMix.getNext();
            if (m >= 1.0f)
            {
                outL = repL;
                outR = repR;
            }
            else
            {
                outL += m * (repL - outL);
                outR += m * (repR - outR);
            }

            if (repeatMix.getTarget() == 0.0f && ! repeatMix.isSmoothing())
                repeating = false;
        }

        l[i] = outL + drums;
        if (r != nullptr)
            r[i] = outR + drums;
    }
}

} // namespace rtx::fx
