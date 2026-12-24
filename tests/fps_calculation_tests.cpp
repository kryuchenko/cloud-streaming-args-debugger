#include "../frame_timing.hpp"
#include <gtest/gtest.h>

TEST(FrameTimingTest, NoTimePassedGivesZeroFps)
{
    const FrameTiming timing = MeasureFrame(1000, 1000);
    EXPECT_FLOAT_EQ(timing.delta_seconds, 0.0f);
    EXPECT_FLOAT_EQ(timing.fps, 0.0f);
}

TEST(FrameTimingTest, SixteenMilliseconds)
{
    const FrameTiming timing = MeasureFrame(1000, 1016);
    EXPECT_FLOAT_EQ(timing.delta_seconds, 0.016f);
    EXPECT_FLOAT_EQ(timing.fps, 62.5f);
}

TEST(FrameTimingTest, OneSecond)
{
    const FrameTiming timing = MeasureFrame(1000, 2000);
    EXPECT_FLOAT_EQ(timing.delta_seconds, 1.0f);
    EXPECT_FLOAT_EQ(timing.fps, 1.0f);
}

TEST(FrameTimingTest, LongUptimeDoesNotLosePrecision)
{
    // A year of uptime: the difference must be taken before going to float.
    const unsigned long long year_ms = 365ULL * 24 * 3600 * 1000;
    EXPECT_FLOAT_EQ(MeasureFrame(year_ms, year_ms + 16).fps, 62.5f);
}
