#pragma once

#include "ParamIDs.h"

#include <cstdint>

namespace rtx::control
{

/**
 * Default mapping for the RTX-1000 hardware controller (an Arduino Leonardo
 * running hardware/leonardo/RTX1000_Controller). Keep in sync with that sketch
 * and with docs/CONTROLLER.md.
 *
 * Knobs send Control Change on MIDI channel 1; buttons send Note On (press,
 * velocity 127) and Note Off (release). Only presses act.
 */
namespace Midi
{
    inline constexpr std::uint8_t channel = 0; // MIDI channel 1

    // Knobs (CC)
    inline constexpr std::uint8_t ccIsoLow    = 20;
    inline constexpr std::uint8_t ccIsoMid    = 21;
    inline constexpr std::uint8_t ccIsoHigh   = 22;
    inline constexpr std::uint8_t ccIsoAmount = 23;
    inline constexpr std::uint8_t ccScene     = 24;
    inline constexpr std::uint8_t ccMix       = 25;

    // Buttons (notes)
    inline constexpr std::uint8_t noteFxOn        = 36;
    inline constexpr std::uint8_t noteTap         = 37;
    inline constexpr std::uint8_t noteIsoOn       = 38;
    inline constexpr std::uint8_t noteIsoSelLow   = 39;
    inline constexpr std::uint8_t noteIsoSelMid   = 40;
    inline constexpr std::uint8_t noteIsoSelHigh  = 41;
    inline constexpr std::uint8_t noteSceneOn     = 42;
    inline constexpr std::uint8_t noteAutoBuild   = 43;
    inline constexpr std::uint8_t noteAutoBreak   = 44;
    inline constexpr std::uint8_t noteIsoFxNext   = 45;
    inline constexpr std::uint8_t noteBuildNext   = 46;
    inline constexpr std::uint8_t noteBreakNext   = 47;
    inline constexpr std::uint8_t noteRelease     = 48;

    /** CC values inside this window count as exact centre (0 dB / no effect). */
    inline constexpr std::uint8_t centreLow = 62, centreHigh = 66;
} // namespace Midi

struct MidiAction
{
    enum class Kind
    {
        none,
        setNormalised, // set paramId to `value` (0..1, the parameter's normalised range)
        toggle,        // flip a bool parameter
        nextChoice,    // step a choice parameter to its next option (wraps)
        tap,           // tap tempo
        autoBuild,     // toggle Scene FX auto build
        autoBreak,     // toggle Scene FX auto break down
        release        // fire Release FX (everything else returns to neutral)
    };

    Kind kind = Kind::none;
    const char* paramId = nullptr;
    float value = 0.0f;
};

/**
 * Knob value for a parameter whose centre means "neutral" (bipolar knobs, and
 * the isolator levels whose skewed range puts 0 dB at the middle). A small
 * window around 64 snaps to exactly 0.5, so a physical knob reliably lands on
 * the bit-identical centre despite pot tolerance and ADC noise.
 */
constexpr float centredFromCC (std::uint8_t v) noexcept
{
    if (v >= Midi::centreLow && v <= Midi::centreHigh)
        return 0.5f;
    if (v < Midi::centreLow)
        return 0.5f * static_cast<float> (v) / static_cast<float> (Midi::centreLow);
    return 0.5f + 0.5f * static_cast<float> (v - Midi::centreHigh) / static_cast<float> (127 - Midi::centreHigh);
}

constexpr float linearFromCC (std::uint8_t v) noexcept { return static_cast<float> (v) / 127.0f; }

/** Translate one short MIDI message into an action (Kind::none if unmapped). */
constexpr MidiAction mapMidi (std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept
{
    using K = MidiAction::Kind;

    if ((status & 0x0F) != Midi::channel)
        return {};

    const std::uint8_t type = status & 0xF0;

    if (type == 0xB0) // Control Change
    {
        switch (data1)
        {
            case Midi::ccIsoLow:    return { K::setNormalised, ParamIDs::isoLevel[0], centredFromCC (data2) };
            case Midi::ccIsoMid:    return { K::setNormalised, ParamIDs::isoLevel[1], centredFromCC (data2) };
            case Midi::ccIsoHigh:   return { K::setNormalised, ParamIDs::isoLevel[2], centredFromCC (data2) };
            case Midi::ccIsoAmount: return { K::setNormalised, ParamIDs::isoAmount,   centredFromCC (data2) };
            case Midi::ccScene:     return { K::setNormalised, ParamIDs::sceneDepth,  centredFromCC (data2) };
            case Midi::ccMix:       return { K::setNormalised, ParamIDs::mix,         linearFromCC (data2) };
            default:                return {};
        }
    }

    // Buttons act on press only. Note On with velocity 0 is a release by MIDI convention.
    if (type != 0x90 || data2 == 0)
        return {};

    switch (data1)
    {
        case Midi::noteFxOn:       return { K::toggle, ParamIDs::fxOn };
        case Midi::noteTap:        return { K::tap };
        case Midi::noteIsoOn:      return { K::toggle, ParamIDs::isoOn };
        case Midi::noteIsoSelLow:  return { K::toggle, ParamIDs::isoSelect[0] };
        case Midi::noteIsoSelMid:  return { K::toggle, ParamIDs::isoSelect[1] };
        case Midi::noteIsoSelHigh: return { K::toggle, ParamIDs::isoSelect[2] };
        case Midi::noteSceneOn:    return { K::toggle, ParamIDs::sceneOn };
        case Midi::noteAutoBuild:  return { K::autoBuild };
        case Midi::noteAutoBreak:  return { K::autoBreak };
        case Midi::noteIsoFxNext:  return { K::nextChoice, ParamIDs::isoFx };
        case Midi::noteBuildNext:  return { K::nextChoice, ParamIDs::sceneBuild };
        case Midi::noteBreakNext:  return { K::nextChoice, ParamIDs::sceneBreak };
        case Midi::noteRelease:    return { K::release };
        default:                   return {};
    }
}

} // namespace rtx::control
