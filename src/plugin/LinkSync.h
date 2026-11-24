#pragma once

#include <cstddef>
#include <memory>

namespace rtx
{

/**
 * Ableton Link peer. rekordbox (LINK on in Performance mode) shares its master
 * tempo and beat grid over Link; this reads them so the RTX-1000 clock follows
 * the track exactly, from the moment Link connects, with no detection delay.
 *
 * RTX-1000 never proposes a tempo of its own: it only listens.
 * The Link headers stay inside LinkSync.cpp (they pull in the asio network library).
 */
class LinkSync
{
public:
    LinkSync();
    ~LinkSync();

    /**
     * Message thread only (Link::enable is not real-time safe). When switching on,
     * `currentBpm` becomes our proposal if we start a session, so we never impose
     * an arbitrary default on rekordbox (a joining peer adopts the session tempo).
     */
    void setEnabled (bool on, double currentBpm);

    // any thread
    bool isEnabled() const;
    std::size_t numPeers() const;

    /** Audio thread, from prepareToPlay: restart the sample-time -> host-time mapping. */
    void resetTimeFilter();

    /**
     * Audio thread, once per block.
     *   sampleTime   : samples processed since prepareToPlay, at the start of this block
     *   offsetMicros : shift applied to the block's time (negative = the audio is older)
     * Returns false when Link is off or no peer is connected (keep the manual/tap clock).
     */
    bool capture (double sampleTime, double offsetMicros, double& bpm, double& beat);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace rtx
