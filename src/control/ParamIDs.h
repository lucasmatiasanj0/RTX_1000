#pragma once

// Parameter identifiers shared by the plug-in, the MIDI map and the tests.
// Plain C++ (no JUCE) so the MIDI mapping can be unit tested on its own.

namespace rtx::ParamIDs
{
    inline constexpr const char* fxOn      = "fxOn";
    inline constexpr const char* mix       = "mix";
    inline constexpr const char* limiterOn = "limiterOn";
    inline constexpr const char* bpm       = "bpm";

    inline constexpr const char* sceneOn     = "sceneOn";
    inline constexpr const char* sceneDepth  = "sceneDepth";
    inline constexpr const char* sceneBuild  = "sceneBuildUp";
    inline constexpr const char* sceneBreak  = "sceneBreakDown";
    inline constexpr const char* sceneLength = "sceneLength";

    inline constexpr const char* isoOn       = "isoOn";
    inline constexpr const char* isoLevel[]  = { "isoLow", "isoMid", "isoHigh" };
    inline constexpr const char* isoSelect[] = { "isoLowSel", "isoMidSel", "isoHighSel" };
    inline constexpr const char* isoFx       = "isoFx";
    inline constexpr const char* isoAmount   = "isoAmount";
    inline constexpr const char* isoTransDiv = "isoTransDiv";
} // namespace rtx::ParamIDs
