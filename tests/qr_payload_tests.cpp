#include "../qr_payload.hpp"
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <gtest/gtest.h>

using qrcodegen::QrCode;

namespace
{

constexpr long long kTime = 1700000000;
const std::string kEmoji = "\xF0\x9F\x8E\xAE";

std::string Build(const std::vector<std::string>& args)
{
    return qr_payload::Build(kTime, 60, args);
}

void ExpectFitsVersion15(const std::string& payload)
{
    EXPECT_LE(payload.size(), qr_payload::kMaxBytes);
    EXPECT_LE(QrCode::encodeText(payload.c_str(), QrCode::Ecc::MEDIUM).getVersion(), 15);
}

} // namespace

TEST(QrPayloadTest, NoArguments)
{
    EXPECT_EQ(Build({}), "t=1700000000;f=60;v=2;argc=0;cut=0;argv=[]");
}

TEST(QrPayloadTest, ArgumentBoundariesAreKept)
{
    EXPECT_EQ(Build({"--title", "My Game", "", " a;b "}),
              "t=1700000000;f=60;v=2;argc=4;cut=0;argv=[\"--title\",\"My Game\",\"\",\" a;b \"]");
}

TEST(QrPayloadTest, JsonStringEscapes)
{
    EXPECT_EQ(qr_payload::JsonString("a\"b\\c"), "\"a\\\"b\\\\c\"");
    EXPECT_EQ(qr_payload::JsonString("\t\n\x1F"), "\"\\u0009\\u000a\\u001f\"");
    EXPECT_EQ(qr_payload::JsonString(kEmoji), "\"" + kEmoji + "\"");
}

TEST(QrPayloadTest, LongestUncutPayload)
{
    const std::string arg(qr_payload::kMaxBytes - Build({""}).size(), 'a');
    const std::string payload = Build({arg});
    EXPECT_EQ(payload.size(), qr_payload::kMaxBytes);
    EXPECT_NE(payload.find(";cut=0;argv=[\"" + arg + "\"]"), std::string::npos);
    ExpectFitsVersion15(payload);
}

TEST(QrPayloadTest, OneByteOverIsCutAndMarked)
{
    const std::string arg(qr_payload::kMaxBytes - Build({""}).size() + 1, 'a');
    const std::string payload = Build({arg});
    EXPECT_NE(payload.find(";argc=1;cut=1;argv=[{\"cut\":\"aaa"), std::string::npos);
    EXPECT_NE(payload.find("a\",\"bytes\":" + std::to_string(arg.size()) + "}]"), std::string::npos);
    EXPECT_EQ(payload.size(), qr_payload::kMaxBytes);
}

TEST(QrPayloadTest, LongArgumentDoesNotHideTheOthers)
{
    const std::string payload = Build({"--first", "--token=" + std::string(800, 'x'), "--last=1"});
    EXPECT_NE(payload.find("argv=[\"--first\",{\"cut\":\"--token=xxx"), std::string::npos);
    EXPECT_NE(payload.find("\"bytes\":808},\"--last=1\"]"), std::string::npos);
    EXPECT_GT(payload.size(), qr_payload::kMaxBytes - 4); // no space is wasted
    ExpectFitsVersion15(payload);
}

TEST(QrPayloadTest, TooManyArgumentsAreLeftOutFromTheEnd)
{
    const std::string payload = Build(std::vector<std::string>(1000, "abc"));
    EXPECT_NE(payload.find(";argc=1000;cut=1;argv=[\"abc\",\"abc\""), std::string::npos);
    EXPECT_EQ(payload.substr(payload.size() - 6), "\"abc\"]");
    EXPECT_GT(payload.size(), qr_payload::kMaxBytes - 6);
    ExpectFitsVersion15(payload);
}

TEST(QrPayloadTest, EveryLengthFits)
{
    // Characters that JSON makes up to six times longer included.
    for (const std::string& unit : {std::string("a"), std::string("\""), std::string("\x01"), kEmoji})
    {
        std::string arg;
        for (int i = 0; i < 500; ++i)
        {
            arg += unit;
            const std::string payload = Build({"--a", arg, arg, "--b"});
            ASSERT_LE(payload.size(), qr_payload::kMaxBytes) << i;
            ASSERT_EQ(payload.substr(payload.size() - 7), ",\"--b\"]") << i;
        }
    }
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
            arg += kEmoji;
        const std::string payload = Build({arg});
        const std::size_t begin = payload.find("{\"cut\":\"") + 8;
        const std::size_t length = payload.find("\",\"bytes\"") - begin;
        EXPECT_EQ((length - shift) % 4, 0u);
        ExpectFitsVersion15(payload);
    }
}

TEST(QrPayloadTest, EncodedCodeHasTheFinderPattern)
{
    const QrCode qr = QrCode::encodeText(qr_payload::Build(kTime, 60, {"--a=1"}).c_str(), QrCode::Ecc::MEDIUM);
    // Top left corner: black ring, white ring, black centre.
    EXPECT_TRUE(qr.getModule(0, 0));
    EXPECT_FALSE(qr.getModule(1, 1));
    EXPECT_TRUE(qr.getModule(3, 3));
}
