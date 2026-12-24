#include "../qr_image.hpp"
#include "../qr_payload.hpp"
#include <gtest/gtest.h>

using qrcodegen::QrCode;

namespace
{
constexpr std::uint32_t kDark = 0xff000000u;
constexpr std::uint32_t kLight = 0xffffffffu;
} // namespace

TEST(QrImageTest, LargestPayloadUsesFourPixelsPerModuleIn340Pixels)
{
    const std::string text(qr_payload::kMaxBytes, 'a');
    const QrCode qr = QrCode::encodeText(text.c_str(), QrCode::Ecc::MEDIUM);
    EXPECT_EQ(qr.getSize(), 77);
    EXPECT_EQ(qr_image::Render(qr, 340).size, 340);
}

TEST(QrImageTest, EveryPixelMatchesItsModuleAndTheBorderIsLight)
{
    const QrCode qr = QrCode::encodeText("t=1700000000;f=60", QrCode::Ecc::MEDIUM);
    const int modules = qr.getSize() + 8;
    const auto image = qr_image::Render(qr, modules * 3 + 2); // 2 spare pixels
    ASSERT_EQ(image.size, modules * 3);
    ASSERT_EQ(image.pixels.size(), static_cast<std::size_t>(image.size) * image.size);
    for (int y = 0; y < image.size; ++y)
    {
        for (int x = 0; x < image.size; ++x)
        {
            const int mx = x / 3 - 4;
            const int my = y / 3 - 4;
            const bool inside = mx >= 0 && my >= 0 && mx < qr.getSize() && my < qr.getSize();
            const auto expected = inside && qr.getModule(mx, my) ? kDark : kLight;
            ASSERT_EQ(image.pixels[static_cast<std::size_t>(y) * image.size + x], expected) << x << "," << y;
        }
    }
}

TEST(QrImageTest, CodeThatDoesNotFitGivesAnEmptyImage)
{
    const QrCode qr = QrCode::encodeText("a", QrCode::Ecc::MEDIUM);
    const auto image = qr_image::Render(qr, qr.getSize());
    EXPECT_EQ(image.size, 0);
    EXPECT_TRUE(image.pixels.empty());
}
