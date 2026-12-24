#include "../pager.hpp"
#include <gtest/gtest.h>

TEST(PagerTest, TurnsPagesByItselfAndStartsOver)
{
    Pager pager;
    pager.Reset(false);
    EXPECT_EQ(pager.Update(3, 1000, false), 0);
    EXPECT_EQ(pager.Update(3, 8999, false), 0);
    EXPECT_EQ(pager.Update(3, 9000, false), 1);
    EXPECT_EQ(pager.Update(3, 17000, false), 2);
    EXPECT_EQ(pager.Update(3, 25000, false), 0);
}

TEST(PagerTest, KeysTurnPagesAndPauseForAMinute)
{
    Pager pager;
    pager.Reset(false);
    pager.Update(3, 1000, false);
    pager.Turn(1, 2000);
    EXPECT_EQ(pager.Update(3, 2000, false), 1);
    EXPECT_EQ(pager.Update(3, 61999, false), 1);
    EXPECT_EQ(pager.Update(3, 62000, false), 2);
}

TEST(PagerTest, KeysStopAtTheFirstAndTheLastPage)
{
    Pager pager;
    pager.Reset(false);
    pager.Update(2, 1000, false);
    pager.Turn(-1, 1000);
    EXPECT_EQ(pager.Update(2, 1000, false), 0);
    pager.Turn(1, 1000);
    pager.Turn(1, 1000);
    EXPECT_EQ(pager.Update(2, 1000, false), 1);
}

TEST(PagerTest, HoldKeepsThePage)
{
    Pager pager;
    pager.Reset(false);
    pager.Update(2, 1000, false);
    EXPECT_EQ(pager.Update(2, 8000, true), 0);
    EXPECT_EQ(pager.Update(2, 15999, false), 0);
    EXPECT_EQ(pager.Update(2, 16000, false), 1);
}

TEST(PagerTest, TextShownFromItsEndStaysThere)
{
    Pager pager;
    pager.Reset(true);
    EXPECT_EQ(pager.Update(5, 1000, false), 4);
    EXPECT_EQ(pager.Update(5, 1000000, false), 4);
    pager.Turn(-1, 1000000);
    EXPECT_EQ(pager.Update(5, 2000000, false), 3);
}

TEST(PagerTest, LastPageIsFull)
{
    EXPECT_EQ(FirstLineOfPage(0, 5, 10), 0);
    EXPECT_EQ(FirstLineOfPage(1, 25, 10), 10);
    EXPECT_EQ(FirstLineOfPage(2, 25, 10), 15);
}
