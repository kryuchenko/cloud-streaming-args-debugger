#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>

// Frame statistics from the start times of consecutive frames in microseconds.
// GetTickCount64() is not precise enough: it advances in steps of about 16 ms,
// so at 60 FPS a frame would seem to take 15, 16 or 31 ms.
class FrameStats
{
  public:
    // Registers a frame and returns the seconds since the previous one.
    float Add(std::int64_t now_us)
    {
        ++frame_count_;
        const std::int64_t gap = frame_count_ == 1 ? 0 : now_us - last_us_;
        last_us_ = now_us;
        if (gap <= 0)
            return 0.0f;

        gaps_.push_back({now_us, gap});
        while (now_us - gaps_.front().end_us >= kMaxGapWindowUs)
            gaps_.pop_front();
        return static_cast<float>(gap) / 1e6f;
    }

    // Average over the frames of the last second, 0 before the second frame.
    float Fps() const
    {
        int frames = 0;
        std::int64_t total_us = 0;
        for (auto gap = gaps_.rbegin(); gap != gaps_.rend() && last_us_ - gap->end_us < kFpsWindowUs; ++gap)
        {
            ++frames;
            total_us += gap->length_us;
        }
        return total_us > 0 ? static_cast<float>(frames * 1e6 / static_cast<double>(total_us)) : 0.0f;
    }

    // Longest time between two frames that ended within the last 5 seconds.
    int MaxGapMs() const
    {
        std::int64_t longest = 0;
        for (const Gap& gap : gaps_)
            longest = (std::max)(longest, gap.length_us);
        return static_cast<int>((longest + 500) / 1000);
    }

    std::uint64_t FrameCount() const
    {
        return frame_count_;
    }

  private:
    struct Gap
    {
        std::int64_t end_us;
        std::int64_t length_us;
    };

    static constexpr std::int64_t kFpsWindowUs = 1'000'000;
    static constexpr std::int64_t kMaxGapWindowUs = 5'000'000;

    std::deque<Gap> gaps_;
    std::int64_t last_us_ = 0;
    std::uint64_t frame_count_ = 0;
};

struct FramePacing
{
    unsigned sync_interval;    // argument of Present()
    std::int64_t min_frame_us; // shortest time between two frame starts
};

// About 60 FPS on any display. `wait_for_vsync` is false where a blocking
// Present() cannot be used; then only the minimum frame time limits the rate.
inline FramePacing PacingFor(unsigned refresh_hz, bool wait_for_vsync)
{
    if (!wait_for_vsync)
        return {0, 16'667};
    if (refresh_hz < 24) // 0 and 1 mean "hardware default"
        refresh_hz = 60;
    // Show every frame for a whole number of refreshes. The minimum time is 10%
    // shorter than that: it must not compete with Present(), only stop the loop
    // from spinning when Present() returns at once.
    const unsigned interval = (std::clamp)((refresh_hz + 30) / 60, 1u, 4u);
    return {interval, 900'000LL * interval / refresh_hz};
}
