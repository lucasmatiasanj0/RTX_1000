#include "SceneFx.h"
#include "StereoEcho.h"

#include "../dsp/Biquad.h"
#include "../dsp/BitCrusher.h"
#include "../dsp/Noise.h"
#include "../dsp/Reverb.h"

#include <algorithm>
#include <cmath>

namespace rtx::fx
{

namespace
{

constexpr double kMaxEchoSeconds = 2.0; // 1 beat at 70 BPM is 0.86 s; headroom for 2 beats
constexpr double kButterworthQ = 0.7071067811865476;

inline float lerp (float a, float b, float t) noexcept { return a + t * (b - a); }

/** Amount at frame i of n, interpolated from a0 (start) to a1 (end). */
inline float amountAt (float a0, float a1, int i, int n) noexcept
{
    return lerp (a0, a1, static_cast<float> (i + 1) / static_cast<float> (n));
}

/** Weight for blending a filtered signal in: reaches 1 at 20 % depth, so the
    filter has no audible jump when it is switched in or out at the centre. */
inline float blendIn (float a) noexcept { return std::min (1.0f, a * 5.0f); }

/** Exponential sweep from lo to hi as a goes 0..1. */
inline double sweep (double lo, double hi, float a) noexcept { return lo * std::pow (hi / lo, static_cast<double> (a)); }

struct StereoBiquad
{
    dsp::Biquad l, r;
    void set (const dsp::BiquadCoefficients& c) noexcept { l.setCoefficients (c); r.setCoefficients (c); }
    void reset() noexcept { l.reset(); r.reset(); }
};

// ======================================================================== Build Up

/** Band-pass sweeping up, fed into a synced echo with rising feedback. */
class BpfEcho final : public SceneEffect
{
public:
    void prepare (double sr) override { fs = sr; echo.prepare (sr, kMaxEchoSeconds); }
    void reset() noexcept override { echo.reset(); bpf.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock& clock) noexcept override
    {
        bpf.set (dsp::BiquadCoefficients::bandPass (fs, sweep (250.0, 8000.0, a1), 1.0 + 2.0 * a1));
        echo.setDelaySamples (clock.samplesForBeats (0.5));
        echo.setFeedback (0.30f + 0.50f * a1);

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            const float fl = bpf.l.processSample (l[i]), fr = bpf.r.processSample (r[i]);
            float wl, wr;
            echo.processFrame (fl, fr, wl, wr);
            const float bp = 0.8f * blendIn (a) * std::sqrt (a);
            l[i] = lerp (l[i], fl, bp) + a * wl;
            r[i] = lerp (r[i], fr, bp) + a * wr;
        }
    }

private:
    double fs = 48000.0;
    StereoBiquad bpf;
    StereoEcho echo;
};

/** Synced echo: feedback and level rise; the time shortens 1 → 1/2 → 1/4 beat. */
class Echo final : public SceneEffect
{
public:
    void prepare (double sr) override { echo.prepare (sr, kMaxEchoSeconds); }
    void reset() noexcept override { echo.reset(); }

    static double beatsFor (float a) noexcept { return a < 0.34f ? 1.0 : (a < 0.67f ? 0.5 : 0.25); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock& clock) noexcept override
    {
        echo.setDelaySamples (clock.samplesForBeats (beatsFor (a1)));
        echo.setFeedback (0.25f + 0.55f * a1);

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            float wl, wr;
            echo.processFrame (l[i], r[i], wl, wr);
            l[i] += a * wl;
            r[i] += a * wr;
        }
    }

private:
    StereoEcho echo;
};

/** White noise through a rising high-pass, level growing with the knob. */
class Noise final : public SceneEffect
{
public:
    void prepare (double sr) override { fs = sr; }
    void reset() noexcept override { hpf.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock&) noexcept override
    {
        hpf.set (dsp::BiquadCoefficients::highPass (fs, sweep (300.0, 9000.0, a1), 1.2));

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            const float level = 0.3f * a * a;
            l[i] += level * hpf.l.processSample (noiseL.next());
            r[i] += level * hpf.r.processSample (noiseR.next());
        }
    }

private:
    double fs = 48000.0;
    StereoBiquad hpf;
    dsp::NoiseGenerator noiseL { 0x1234567u }, noiseR { 0x7654321u };
};

/** Echo whose repeats are pitched (up for Spiral Up, down for Spiral Down). */
class Spiral final : public SceneEffect
{
public:
    explicit Spiral (bool up) : direction (up ? 1.0 : -1.0) {}

    void prepare (double sr) override { echo.prepare (sr, kMaxEchoSeconds); }
    void reset() noexcept override { echo.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock& clock) noexcept override
    {
        echo.setDelaySamples (clock.samplesForBeats (0.5));
        echo.setFeedback (0.45f + 0.40f * a1);
        echo.setPitchSemitones (direction * (2.0 + 3.0 * a1));

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            // Spiral Down is on the Break Down side: it also pulls the dry back.
            const float dry = direction > 0.0 ? 1.0f : 1.0f - 0.5f * a;
            float wl, wr;
            echo.processFrame (l[i], r[i], wl, wr);
            l[i] = dry * l[i] + a * wl;
            r[i] = dry * r[i] + a * wr;
        }
    }

private:
    double direction;
    StereoEcho echo;
};

/** Reverb whose size and level grow, with a rising high-pass into the tail. */
class ReverbUp final : public SceneEffect
{
public:
    void prepare (double sr) override { fs = sr; reverb.prepare (sr); reverb.setDamping (0.2f); }
    void reset() noexcept override { reverb.reset(); hpf.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock&) noexcept override
    {
        reverb.setSize (0.5f + 0.5f * a1);
        hpf.set (dsp::BiquadCoefficients::highPass (fs, sweep (100.0, 1200.0, a1), kButterworthQ));

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            float wl, wr;
            reverb.processFrame (hpf.l.processSample (l[i]), hpf.r.processSample (r[i]), wl, wr);
            l[i] += 2.5f * a * wl;
            r[i] += 2.5f * a * wr;
        }
    }

private:
    double fs = 48000.0;
    dsp::Reverb reverb;
    StereoBiquad hpf;
};

// ======================================================================== Break Down

/** A sweeping filter (HPF up / LPF down) on the whole signal plus a synced echo. */
class FilterEcho final : public SceneEffect
{
public:
    explicit FilterEcho (bool highPass) : isHighPass (highPass) {}

    void prepare (double sr) override { fs = sr; echo.prepare (sr, kMaxEchoSeconds); }
    void reset() noexcept override { echo.reset(); filter.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock& clock) noexcept override
    {
        filter.set (isHighPass ? dsp::BiquadCoefficients::highPass (fs, sweep (20.0, 8000.0, a1), 0.9)
                               : dsp::BiquadCoefficients::lowPass (fs, sweep (20000.0, 250.0, a1), 0.9));
        echo.setDelaySamples (clock.samplesForBeats (0.5));
        echo.setFeedback (0.40f);

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            const float fl = filter.l.processSample (l[i]), fr = filter.r.processSample (r[i]);
            float wl, wr;
            echo.processFrame (fl, fr, wl, wr);
            const float w = blendIn (a);
            l[i] = lerp (l[i], fl, w) + 0.5f * a * wl;
            r[i] = lerp (r[i], fr, w) + 0.5f * a * wr;
        }
    }

private:
    bool isHighPass;
    double fs = 48000.0;
    StereoBiquad filter;
    StereoEcho echo;
};

/** Bit-crusher / sample-rate reducer getting harsher, into an echo. */
class CrushEcho final : public SceneEffect
{
public:
    void prepare (double sr) override { echo.prepare (sr, kMaxEchoSeconds); }
    void reset() noexcept override { echo.reset(); crushL.reset(); crushR.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock& clock) noexcept override
    {
        for (auto* c : { &crushL, &crushR })
        {
            c->setBits (16.0f - 12.0f * a1);
            c->setDownsample (1.0f + 11.0f * a1);
        }
        echo.setDelaySamples (clock.samplesForBeats (0.25));
        echo.setFeedback (0.35f);

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            const float w = blendIn (a);
            const float cl = lerp (l[i], crushL.processSample (l[i]), w);
            const float cr = lerp (r[i], crushR.processSample (r[i]), w);
            float wl, wr;
            echo.processFrame (cl, cr, wl, wr);
            l[i] = cl + 0.5f * a * wl;
            r[i] = cr + 0.5f * a * wr;
        }
    }

private:
    dsp::BitCrusher crushL, crushR;
    StereoEcho echo;
};

/** The dry signal fades out while a darkening reverb tail takes over. */
class ReverbDown final : public SceneEffect
{
public:
    void prepare (double sr) override { fs = sr; reverb.prepare (sr); reverb.setSize (0.85f); }
    void reset() noexcept override { reverb.reset(); lpf.reset(); }

    void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock&) noexcept override
    {
        reverb.setDamping (0.3f + 0.7f * a1);
        lpf.set (dsp::BiquadCoefficients::lowPass (fs, sweep (12000.0, 800.0, a1), kButterworthQ));

        for (int i = 0; i < n; ++i)
        {
            const float a = amountAt (a0, a1, i, n);
            float wl, wr;
            reverb.processFrame (l[i], r[i], wl, wr);
            const float wet = 2.5f * std::min (1.0f, a * 2.0f);
            const float dry = 1.0f - a;
            l[i] = dry * l[i] + wet * lpf.l.processSample (wl);
            r[i] = dry * r[i] + wet * lpf.r.processSample (wr);
        }
    }

private:
    double fs = 48000.0;
    dsp::Reverb reverb;
    StereoBiquad lpf;
};

} // namespace

// ======================================================================== SceneFx

SceneFx::SceneFx()
{
    buildUp.effects = { std::make_unique<BpfEcho>(), std::make_unique<Echo>(), std::make_unique<Noise>(),
                        std::make_unique<Spiral> (true), std::make_unique<ReverbUp>() };
    breakDown.effects = { std::make_unique<FilterEcho> (true), std::make_unique<FilterEcho> (false),
                          std::make_unique<CrushEcho>(), std::make_unique<Spiral> (false), std::make_unique<ReverbDown>() };
}

SceneFx::~SceneFx() = default;

void SceneFx::prepare (double newSampleRate, int, int)
{
    sampleRate = newSampleRate;
    depth.prepare (sampleRate, kSmoothingSeconds);

    for (auto* side : { &buildUp, &breakDown })
    {
        for (auto& e : side->effects)
            e->prepare (sampleRate);
        side->switchGain.prepare (sampleRate, kSmoothingSeconds);
    }

    reset();
}

void SceneFx::reset() noexcept
{
    depth.snapToTarget();
    autoDirection = 0;
    autoProgress = 0.0;

    for (auto* side : { &buildUp, &breakDown })
    {
        for (auto& e : side->effects)
            e->reset();
        side->active = side->pending;
        side->switchGain.setImmediate (1.0f);
        side->idle = true;
    }
}

void SceneFx::setDepth (float bipolar) noexcept
{
    const float d = std::clamp (bipolar, -1.0f, 1.0f);
    if (d != manualDepth)
        autoDirection = 0; // touching the knob takes over from auto mode
    manualDepth = d;
}

void SceneFx::setBuildUpEffect (int index) noexcept { buildUp.pending = std::clamp (index, 0, kNumEffects - 1); }
void SceneFx::setBreakDownEffect (int index) noexcept { breakDown.pending = std::clamp (index, 0, kNumEffects - 1); }

void SceneFx::handleAutoRequest() noexcept
{
    switch (static_cast<AutoRequest> (autoRequest.exchange (0, std::memory_order_relaxed)))
    {
        case AutoRequest::build:     autoDirection = 1;  autoProgress = 0.0; break;
        case AutoRequest::breakDown: autoDirection = -1; autoProgress = 0.0; break;
        case AutoRequest::cancel:    autoDirection = 0;  break;
        case AutoRequest::none:      break;
    }
}

void SceneFx::processSide (Side& side, float* l, float* r, int n, float a0, float a1, const dsp::Clock& clock) noexcept
{
    if (a0 <= 0.0f && a1 <= 0.0f)
    {
        // Centre: leave the audio untouched; clear tails once so the next
        // engagement starts clean. Pending effect changes apply instantly here.
        if (! side.idle)
        {
            for (auto& e : side.effects)
                e->reset();
            side.idle = true;
        }
        side.active = side.pending;
        side.switchGain.setImmediate (1.0f);
        return;
    }

    side.idle = false;

    // Effect changed while engaged: fade the old one out, swap, fade the new one in.
    if (side.pending != side.active && side.switchGain.getTarget() > 0.0f)
        side.switchGain.setTarget (0.0f);

    if (! side.switchGain.isSmoothing() && side.switchGain.getTarget() <= 0.0f)
    {
        side.active = side.pending;
        side.effects[static_cast<std::size_t> (side.active)]->reset();
        side.switchGain.setTarget (1.0f);
    }

    std::copy (l, l + n, dryL.begin());
    std::copy (r, r + n, dryR.begin());

    side.effects[static_cast<std::size_t> (side.active)]->process (l, r, n, a0, a1, clock);

    if (side.switchGain.isSmoothing() || side.switchGain.getTarget() < 1.0f)
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = side.switchGain.getNext();
            l[i] = dryL[static_cast<std::size_t> (i)] + g * (l[i] - dryL[static_cast<std::size_t> (i)]);
            r[i] = dryR[static_cast<std::size_t> (i)] + g * (r[i] - dryR[static_cast<std::size_t> (i)]);
        }
    }
}

void SceneFx::process (float* const* channels, int numChannels, int numSamples, const dsp::Clock& clock) noexcept
{
    handleAutoRequest();

    float* l = channels[0];
    float* r = numChannels > 1 ? channels[1] : channels[0];
    const bool mono = numChannels < 2;

    const double autoStepPerSample = 1.0 / std::max (1.0, clock.samplesForBeats (lengthBeats));

    for (int offset = 0; offset < numSamples; offset += kSubBlock)
    {
        const int n = std::min (kSubBlock, numSamples - offset);

        float target = manualDepth;
        if (autoDirection != 0)
        {
            autoProgress = std::min (1.0, autoProgress + autoStepPerSample * n);
            target = static_cast<float> (autoDirection) * static_cast<float> (autoProgress);
        }
        depth.setTarget (enabled ? target : 0.0f);

        const float d0 = depth.getCurrent();
        depth.skip (n);
        const float d1 = depth.getCurrent();

        if (d0 == 0.0f && d1 == 0.0f && buildUp.idle && breakDown.idle)
            continue; // bit-identical pass-through

        // Mono: process a scratch copy as the right channel and discard it.
        std::array<float, kSubBlock> monoScratch {};
        float* rr = r + offset;
        if (mono)
        {
            std::copy (l + offset, l + offset + n, monoScratch.begin());
            rr = monoScratch.data();
        }

        processSide (buildUp, l + offset, rr, n, std::max (d0, 0.0f), std::max (d1, 0.0f), clock);
        processSide (breakDown, l + offset, rr, n, std::max (-d0, 0.0f), std::max (-d1, 0.0f), clock);
    }

    displayedDepth.store (depth.getCurrent(), std::memory_order_relaxed);
    displayedAuto.store (autoDirection, std::memory_order_relaxed);
}

} // namespace rtx::fx
