#include "../frame_timing.hpp"
#include <gtest/gtest.h>

namespace
{

// Adds `count` frames `gap_us` apart and returns the time of the last one.
std::int64_t AddFrames(FrameStats& stats, std::int64_t start_us, int count, std::int64_t gap_us)
{
    for (int i = 0; i < count; ++i)
        stats.Add(start_us += gap_us);
    return start_us;
}

} // namespace

TEST(FrameStatsTest, FirstFrameHasNoDuration)
{
    FrameStats stats;
    EXPECT_FLOAT_EQ(stats.Add(123'456'789), 0.0f);
    EXPECT_FLOAT_EQ(stats.Fps(), 0.0f);
    EXPECT_EQ(stats.MaxGapMs(), 0);
    EXPECT_EQ(stats.FrameCount(), 1u);
}

TEST(FrameStatsTest, ReturnsSecondsSinceThePreviousFrame)
{
    FrameStats stats;
    stats.Add(1'000'000);
    EXPECT_FLOAT_EQ(stats.Add(1'016'667), 0.016667f);
    EXPECT_FLOAT_EQ(stats.Add(1'516'667), 0.5f);
}

TEST(FrameStatsTest, SteadyFrames)
{
    FrameStats stats;
    AddFrames(stats, 0, 600, 16'667);
    EXPECT_NEAR(stats.Fps(), 60.0f, 0.1f);
    EXPECT_EQ(stats.MaxGapMs(), 17);
    EXPECT_EQ(stats.FrameCount(), 600u);
}

TEST(FrameStatsTest, FpsIsAnAverageNotTheLastFrame)
{
    FrameStats stats;
    std::int64_t now = 0;
    for (int i = 0; i < 100; ++i)
    {
        stats.Add(now += 10'000);
        stats.Add(now += 30'000);
    }
    EXPECT_NEAR(stats.Fps(), 50.0f, 1.0f);
}

TEST(FrameStatsTest, LongGapIsRememberedForFiveSeconds)
{
    FrameStats stats;
    std::int64_t now = AddFrames(stats, 0, 60, 16'667);
    stats.Add(now += 400'000);
    now = AddFrames(stats, now, 240, 16'667); // 4 s
    EXPECT_EQ(stats.MaxGapMs(), 400);
    AddFrames(stats, now, 120, 16'667); // 6 s
    EXPECT_EQ(stats.MaxGapMs(), 17);
}

TEST(FrameStatsTest, GapLongerThanTheWindowsIsReported)
{
    FrameStats stats;
    const std::int64_t now = AddFrames(stats, 0, 60, 16'667);
    stats.Add(now + 8'000'000);
    EXPECT_EQ(stats.MaxGapMs(), 8000);
    EXPECT_NEAR(stats.Fps(), 0.125f, 0.001f);
}

TEST(FrameStatsTest, RepeatedTimeIsCountedButNotMeasured)
{
    FrameStats stats;
    stats.Add(1000);
    EXPECT_FLOAT_EQ(stats.Add(1000), 0.0f);
    EXPECT_FLOAT_EQ(stats.Fps(), 0.0f);
    EXPECT_EQ(stats.FrameCount(), 2u);
}

TEST(FramePacingTest, ShowsEachFrameForAWholeNumberOfRefreshes)
{
    const struct
    {
        unsigned hz;
        unsigned interval;
    } cases[] = {{30, 1}, {59, 1}, {60, 1}, {75, 1}, {120, 2}, {144, 2}, {165, 3}, {240, 4}, {360, 4}};
    for (const auto& c : cases)
    {
        const FramePacing pacing = PacingFor(c.hz, true);
        EXPECT_EQ(pacing.sync_interval, c.interval) << c.hz;
        const double shown_us = 1e6 * c.interval / c.hz;
        EXPECT_LT(pacing.min_frame_us, shown_us) << c.hz;
        EXPECT_GT(pacing.min_frame_us, 0.85 * shown_us) << c.hz;
    }
}

TEST(FramePacingTest, UnknownRefreshRateMeansSixty)
{
    for (const unsigned hz : {0u, 1u})
    {
        EXPECT_EQ(PacingFor(hz, true).sync_interval, 1u);
        EXPECT_EQ(PacingFor(hz, true).min_frame_us, 15'000);
    }
}

TEST(FramePacingTest, WithoutVsyncTheLoopIsLimitedToSixty)
{
    EXPECT_EQ(PacingFor(144, false).sync_interval, 0u);
    EXPECT_EQ(PacingFor(144, false).min_frame_us, 16'667);
}
