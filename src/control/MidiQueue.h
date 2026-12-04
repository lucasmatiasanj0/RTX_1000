#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace rtx::control
{

/** A short MIDI message (status + two data bytes) packed into 32 bits. */
struct ShortMidi
{
    std::uint8_t status = 0, data1 = 0, data2 = 0;

    std::uint32_t pack() const noexcept
    {
        return static_cast<std::uint32_t> (status) << 16 | static_cast<std::uint32_t> (data1) << 8 | data2;
    }

    static ShortMidi unpack (std::uint32_t v) noexcept
    {
        return { static_cast<std::uint8_t> (v >> 16), static_cast<std::uint8_t> (v >> 8), static_cast<std::uint8_t> (v) };
    }
};

/**
 * Single-producer / single-consumer lock-free queue. The audio thread pushes
 * incoming controller MIDI; a control thread pops and applies it, so nothing
 * on the audio thread ever touches parameters, locks or the message queue.
 * When full, new messages are dropped (push returns false).
 */
class MidiQueue
{
public:
    static constexpr std::size_t kCapacity = 512; // power of two

    bool push (ShortMidi m) noexcept
    {
        const auto w = write.load (std::memory_order_relaxed);
        const auto r = read.load (std::memory_order_acquire);
        if (w - r >= kCapacity)
            return false;
        slots[w & (kCapacity - 1)] = m.pack();
        write.store (w + 1, std::memory_order_release);
        return true;
    }

    bool pop (ShortMidi& out) noexcept
    {
        const auto r = read.load (std::memory_order_relaxed);
        const auto w = write.load (std::memory_order_acquire);
        if (r == w)
            return false;
        out = ShortMidi::unpack (slots[r & (kCapacity - 1)]);
        read.store (r + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<std::uint32_t, kCapacity> slots {};
    std::atomic<std::size_t> write { 0 }, read { 0 };
};

} // namespace rtx::control
