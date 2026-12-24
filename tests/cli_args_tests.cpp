#include "../cli_args_display.hpp"
#include <gtest/gtest.h>
#include <string>
#include <vector>

TEST(CliArgsTest, Header)
{
    EXPECT_EQ(BuildCliHeaderText({}), L"No arguments were received.");
    EXPECT_EQ(BuildCliHeaderText({L"a", L""}), L"Arguments: 2");
}

TEST(CliArgsTest, OrdinaryArgumentsAreShownAsTheyAre)
{
    for (const std::wstring arg : {L"--mode=fast", L"My Game: Gold Edition", L"C:\\new\\table", L"say \"hi\" now",
                                   L"\x4E16\x754C", L"--token=eyJhbGciOiJIUzI1NiJ9.payload"})
        EXPECT_EQ(FormatCliArgument(arg), arg);
}

TEST(CliArgsTest, QuotesShowTheLimitsOfTheArgument)
{
    EXPECT_EQ(FormatCliArgument(L""), L"\"\"");
    EXPECT_EQ(FormatCliArgument(L" a"), L"\" a\"");
    EXPECT_EQ(FormatCliArgument(L"a "), L"\"a \"");
    // Two literal quotes must not look like an empty argument.
    EXPECT_EQ(FormatCliArgument(L"\"\""), L"\"\"\"\"");
}

TEST(CliArgsTest, ControlCharactersBecomeSymbols)
{
    EXPECT_EQ(FormatCliArgument(L"a\tb\nc\x7F"
                                L"d"),
              L"a\x2409"
              L"b\x240A"
              L"c\x2421"
              L"d");
}

TEST(CliArgsTest, OneArgumentPerLine)
{
    const CliArgsText result = BuildCliArgsText({L"--a", L"", L"line\nfeed", L"z"});
    EXPECT_EQ(result.text, L"--a\n\"\"\nline\x240A"
                           L"feed\nz");
    EXPECT_EQ(result.starts, (std::vector<std::size_t>{0, 4, 7, 17}));
}

TEST(CliArgsTest, NoArguments)
{
    const CliArgsText result = BuildCliArgsText({});
    EXPECT_TRUE(result.text.empty());
    EXPECT_TRUE(result.starts.empty());
}
