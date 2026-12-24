#include "../layout.hpp"
#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

using layout::Box;

namespace
{

std::vector<std::pair<std::string, Box>> Boxes(const layout::Screen& s)
{
    return {{"title", s.title},   {"header", s.header},        {"panel", s.panel},
            {"status", s.status}, {"prompt", s.prompt},        {"input", s.input},
            {"qr", s.qr},         {"stats", s.stats},          {"cube", s.cube},
            {"meter", s.meter},   {"microphone", s.microphone}};
}

bool Overlap(const Box& a, const Box& b)
{
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

} // namespace

class LayoutTest : public ::testing::TestWithParam<std::pair<int, int>>
{
};

TEST_P(LayoutTest, BoxesAreInsideTheScreenAndDoNotOverlap)
{
    const auto [width, height] = GetParam();
    const auto boxes = Boxes(layout::Compute(width, height));
    for (std::size_t i = 0; i < boxes.size(); ++i)
    {
        const auto& [name, box] = boxes[i];
        EXPECT_GT(box.width, 0) << name;
        EXPECT_GT(box.height, 0) << name;
        EXPECT_GE(box.x, 0) << name;
        EXPECT_GE(box.y, 0) << name;
        EXPECT_LE(box.right(), width) << name;
        EXPECT_LE(box.bottom(), height) << name;
        for (std::size_t j = i + 1; j < boxes.size(); ++j)
            EXPECT_FALSE(Overlap(box, boxes[j].second)) << name << " and " << boxes[j].first;
    }
}

TEST_P(LayoutTest, LargestQrCodeKeepsFourPixelsPerModule)
{
    const auto [width, height] = GetParam();
    if (width < 800 || height < 600)
        GTEST_SKIP() << "smaller than the supported size";
    EXPECT_GE(layout::Compute(width, height).qr.width / 85, 4);
}

INSTANTIATE_TEST_SUITE_P(Resolutions, LayoutTest,
                         ::testing::Values(std::pair{640, 480}, std::pair{800, 600}, std::pair{1024, 768},
                                           std::pair{1280, 720}, std::pair{1366, 768}, std::pair{1920, 1080},
                                           std::pair{2560, 1080}, std::pair{2560, 1440}, std::pair{3840, 2160},
                                           std::pair{1080, 1920}),
                         [](const auto& param)
                         { return std::to_string(param.param.first) + "x" + std::to_string(param.param.second); });
