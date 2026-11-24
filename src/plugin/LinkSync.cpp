#include "LinkSync.h"

#include <ableton/Link.hpp>
#include <ableton/link/HostTimeFilter.hpp>

#include <chrono>

namespace rtx
{

namespace
{
constexpr double kQuantum = 4.0; // one bar: beats line up with rekordbox's bars
}

struct LinkSync::Impl
{
    ableton::Link link { 120.0 };
    ableton::link::HostTimeFilter<ableton::link::platform::Clock> hostTime;
};

LinkSync::LinkSync() : impl (std::make_unique<Impl>()) {}

LinkSync::~LinkSync()
{
    impl->link.enable (false);
}

void LinkSync::setEnabled (bool on, double currentBpm)
{
    if (impl->link.isEnabled() == on)
        return;

    if (on && currentBpm > 0.0)
    {
        auto state = impl->link.captureAppSessionState();
        state.setTempo (currentBpm, impl->link.clock().micros());
        impl->link.commitAppSessionState (state);
    }
    impl->link.enable (on);
}

bool LinkSync::isEnabled() const { return impl->link.isEnabled(); }
std::size_t LinkSync::numPeers() const { return impl->link.numPeers(); }

void LinkSync::resetTimeFilter() { impl->hostTime.reset(); }

bool LinkSync::capture (double sampleTime, double offsetMicros, double& bpm, double& beat)
{
    if (! impl->link.isEnabled() || impl->link.numPeers() == 0)
        return false;

    const auto time = impl->hostTime.sampleTimeToHostTime (sampleTime)
                    + std::chrono::microseconds (static_cast<long long> (offsetMicros));
    const auto session = impl->link.captureAudioSessionState();
    bpm = session.tempo();
    beat = session.beatAtTime (time, kQuantum);
    return true;
}

} // namespace rtx
