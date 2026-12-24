#include "../qr_payload.hpp"
#include "../qrcodegen.hpp"
#include <gtest/gtest.h>

using qrcodegen::QrCode;

namespace
{
constexpr long long kTime = 1700000000;

// Size of "t=1700000000;f=60;args=" plus the space after the argument.
constexpr std::size_t kOverhead = 24;
} // namespace

TEST(QrPayloadTest, NoArguments)
{
    EXPECT_EQ(qr_payload::Build(kTime, 60, {}), "t=1700000000;f=60");
}

TEST(QrPayloadTest, ShortArgumentsKeepTheExistingFormat)
{
    EXPECT_EQ(qr_payload::Build(kTime, 60, {"--a=1", "b"}), "t=1700000000;f=60;args=--a=1 b ");
}

TEST(QrPayloadTest, LongestUncutPayloadEncodes)
{
    const std::string arg(qr_payload::kMaxBytes - kOverhead, 'a');
    const std::string payload = qr_payload::Build(kTime, 60, {arg});
    EXPECT_EQ(payload.size(), qr_payload::kMaxBytes);
    EXPECT_NE(payload.find(";args=" + arg), std::string::npos);
    EXPECT_NO_THROW(QrCode::encodeText(payload.c_str(), QrCode::Ecc::MEDIUM));
}

TEST(QrPayloadTest, OneByteOverIsCutAndMarked)
{
    const std::string arg(qr_payload::kMaxBytes - kOverhead + 1, 'a');
    const std::string payload = qr_payload::Build(kTime, 60, {arg});
    EXPECT_EQ(payload.size(), qr_payload::kMaxBytes);
    EXPECT_EQ(payload.find(";args="), std::string::npos);
    EXPECT_NE(payload.find(";args_total=" + std::to_string(arg.size() + 1) + ";args_cut=aaa"), std::string::npos);
    EXPECT_NO_THROW(QrCode::encodeText(payload.c_str(), QrCode::Ecc::MEDIUM));
}

TEST(QrPayloadTest, EncodedCodeHasTheFinderPattern)
{
    const QrCode qr = QrCode::encodeText(qr_payload::Build(kTime, 60, {"--a=1"}).c_str(), QrCode::Ecc::MEDIUM);
    // Top left corner: black ring, white ring, black centre.
    EXPECT_TRUE(qr.getModule(0, 0));
    EXPECT_FALSE(qr.getModule(1, 1));
    EXPECT_TRUE(qr.getModule(3, 3));
}

TEST(QrPayloadTest, TruncateUtf8KeepsWholeCharacters)
{
    const std::string emoji = "\xF0\x9F\x8E\xAE";
    const std::string text = emoji + "b";
    for (std::size_t limit = 0; limit < 4; ++limit)
        EXPECT_EQ(qr_payload::TruncateUtf8(text, limit), "") << limit;
    EXPECT_EQ(qr_payload::TruncateUtf8(text, 4), emoji);
    EXPECT_EQ(qr_payload::TruncateUtf8(text, 5), text);
}

TEST(QrPayloadTest, CutNeverSplitsAUtf8Character)
{
    // Shift the cut point across every byte of a 4-byte character.
    for (std::size_t shift = 0; shift < 4; ++shift)
    {
        std::string arg(shift, 'a');
        for (int i = 0; i < 1000; ++i)
            arg += "\xF0\x9F\x8E\xAE";
        const std::string payload = qr_payload::Build(kTime, 60, {arg});
        const std::string cut = payload.substr(payload.find(";args_cut=") + 10);
        EXPECT_EQ((cut.size() - shift) % 4, 0u);
        EXPECT_GT(payload.size(), qr_payload::kMaxBytes - 4);
        EXPECT_NO_THROW(QrCode::encodeText(payload.c_str(), QrCode::Ecc::MEDIUM));
    }
}
