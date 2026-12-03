#pragma once

#include <algorithm>
#include <chrono>
#include <optional>

namespace p2_psp {

class DisplaySchedule {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Period = std::chrono::microseconds;

    void reset() noexcept {
        next_.reset();
        latch_.reset();
    }

    void latch(Time now) noexcept {
        latch_ = now;
        if (!next_) next_ = now;
    }

    [[nodiscard]] std::optional<Time> next() const noexcept { return next_; }

    [[nodiscard]] std::optional<Time> take_due(Time now, Period period) noexcept {
        if (!next_ || *next_ > now) return std::nullopt;
        // After a stall, present once for the latest slot and keep the original phase.
        const Time slot = *next_ + period * ((now - *next_) / period);
        next_ = slot + period;
        return slot;
    }

    [[nodiscard]] float interpolation(Time slot, Period display_period, Period guest_period) const noexcept {
        if (!latch_ || display_period >= guest_period) return 1.0f;
        const auto elapsed = std::chrono::duration<float>(slot - *latch_ + display_period).count();
        return std::clamp(elapsed / std::chrono::duration<float>(guest_period).count(), 0.0f, 1.0f);
    }

private:
    std::optional<Time> next_;
    std::optional<Time> latch_;
};

} // namespace p2_psp
