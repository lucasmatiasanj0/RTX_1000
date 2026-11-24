#pragma once

#include <cmath>
#include <numbers>

namespace rtx::dsp
{

/** Normalised biquad coefficients (a0 == 1). */
struct BiquadCoefficients
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    // RBJ Audio EQ Cookbook designs. All take frequency in Hz.
    static BiquadCoefficients lowPass (double sampleRate, double freq, double q) noexcept
    {
        const auto [w0, cosw, alpha] = prewarp (sampleRate, freq, q);
        const double a0 = 1.0 + alpha;
        return normalise ((1.0 - cosw) * 0.5, 1.0 - cosw, (1.0 - cosw) * 0.5, a0, -2.0 * cosw, 1.0 - alpha);
    }

    static BiquadCoefficients highPass (double sampleRate, double freq, double q) noexcept
    {
        const auto [w0, cosw, alpha] = prewarp (sampleRate, freq, q);
        const double a0 = 1.0 + alpha;
        return normalise ((1.0 + cosw) * 0.5, -(1.0 + cosw), (1.0 + cosw) * 0.5, a0, -2.0 * cosw, 1.0 - alpha);
    }

    /** Constant 0 dB peak gain band-pass. */
    static BiquadCoefficients bandPass (double sampleRate, double freq, double q) noexcept
    {
        const auto [w0, cosw, alpha] = prewarp (sampleRate, freq, q);
        const double a0 = 1.0 + alpha;
        return normalise (alpha, 0.0, -alpha, a0, -2.0 * cosw, 1.0 - alpha);
    }

    static BiquadCoefficients allPass (double sampleRate, double freq, double q) noexcept
    {
        const auto [w0, cosw, alpha] = prewarp (sampleRate, freq, q);
        const double a0 = 1.0 + alpha;
        return normalise (1.0 - alpha, -2.0 * cosw, 1.0 + alpha, a0, -2.0 * cosw, 1.0 - alpha);
    }

private:
    struct Warped { double w0, cosw, alpha; };

    static Warped prewarp (double sampleRate, double freq, double q) noexcept
    {
        const double nyquistSafe = std::fmin (freq, sampleRate * 0.49);
        const double w0 = 2.0 * std::numbers::pi * std::fmax (nyquistSafe, 1.0) / sampleRate;
        return { w0, std::cos (w0), std::sin (w0) / (2.0 * q) };
    }

    static BiquadCoefficients normalise (double b0, double b1, double b2, double a0, double a1, double a2) noexcept
    {
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }
};

/**
 * Transposed direct form II biquad, single channel.
 * State is kept in double precision so low cut-offs at 96 kHz stay clean; tiny
 * state values are flushed to zero so silence never decays into denormals.
 */
class Biquad
{
public:
    void setCoefficients (const BiquadCoefficients& c) noexcept { coeffs = c; }
    const BiquadCoefficients& getCoefficients() const noexcept { return coeffs; }

    void reset() noexcept { z1 = z2 = 0.0; }

    float processSample (float in) noexcept
    {
        const double x = in;
        const double y = coeffs.b0 * x + z1;
        z1 = coeffs.b1 * x - coeffs.a1 * y + z2;
        z2 = coeffs.b2 * x - coeffs.a2 * y;

        if (std::fabs (z1) < kFlush) z1 = 0.0;
        if (std::fabs (z2) < kFlush) z2 = 0.0;

        return static_cast<float> (y);
    }

    void process (float* data, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
            data[i] = processSample (data[i]);
    }

private:
    static constexpr double kFlush = 1.0e-20;
    BiquadCoefficients coeffs;
    double z1 = 0.0, z2 = 0.0;
};

} // namespace rtx::dsp
