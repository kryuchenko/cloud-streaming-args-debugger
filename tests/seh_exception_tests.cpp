// Tests for RawAudioThreadWithSEH from seh_wrapper.cpp. Built as a separate
// executable: it links the real wrapper, but replaces the audio thread body and
// the logger with the definitions below.
#include "../audio_capture.hpp"

#include <gtest/gtest.h>
#include <string>
#include <vector>

extern "C" DWORD WINAPI RawAudioThreadWithSEH(LPVOID param) noexcept;

namespace
{
constexpr DWORD kNoException = 0;
constexpr DWORD kCustomCode = 0xE0001234;

DWORD g_exception_to_raise = kNoException;
int g_thread_main_calls = 0;
std::vector<std::wstring> g_log;
} // namespace

AudioCapture::~AudioCapture() = default;

DWORD AudioCapture::ThreadMain()
{
    ++g_thread_main_calls;
    if (g_exception_to_raise != kNoException)
    {
        // Access violations carry two parameters: the operation (1 = write) and
        // the address. Other codes ignore them.
        const ULONG_PTR arguments[2] = {1, 0};
        RaiseException(g_exception_to_raise, 0, 2, arguments);
    }
    return 42;
}

void LogSEH(const wchar_t* message)
{
    g_log.emplace_back(message);
}

class SehWrapperTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        g_exception_to_raise = kNoException;
        g_thread_main_calls = 0;
        g_log.clear();
    }

    // Runs the wrapper as a thread entry point, the way AudioCapture does.
    static DWORD RunThread(LPVOID param)
    {
        HANDLE thread = CreateThread(nullptr, 0, RawAudioThreadWithSEH, param, 0, nullptr);
        if (!thread)
        {
            ADD_FAILURE() << "CreateThread failed";
            return 0;
        }
        // No timeout: a stuck thread must not outlive the test and touch its
        // state. CTest kills the process when its own time limit expires.
        EXPECT_EQ(WaitForSingleObject(thread, INFINITE), WAIT_OBJECT_0);
        DWORD exit_code = 0;
        EXPECT_TRUE(GetExitCodeThread(thread, &exit_code));
        CloseHandle(thread);
        return exit_code;
    }

    AudioCapture capture;
};

TEST_F(SehWrapperTest, ReturnsThreadMainResult)
{
    EXPECT_EQ(RunThread(&capture), 42u);
    EXPECT_EQ(g_thread_main_calls, 1);
    EXPECT_TRUE(g_log.empty());
}

TEST_F(SehWrapperTest, NullParameterDoesNotReachThreadMain)
{
    EXPECT_EQ(RunThread(nullptr), 0xC0000005u);
    EXPECT_EQ(g_thread_main_calls, 0);
}

TEST_F(SehWrapperTest, AccessViolationIsLoggedAndReturned)
{
    g_exception_to_raise = static_cast<DWORD>(EXCEPTION_ACCESS_VIOLATION);
    EXPECT_EQ(RunThread(&capture), 0xC0000005u);
    ASSERT_EQ(g_log.size(), 1u);
    EXPECT_EQ(g_log[0], L"SEH: Access violation in audio thread (0xC0000005)");
}

// Covers only the branch for this code. Handling a stack that is really
// exhausted cannot be tested reliably inside the test process.
TEST_F(SehWrapperTest, StackOverflowCodeIsLoggedAndReturned)
{
    g_exception_to_raise = static_cast<DWORD>(EXCEPTION_STACK_OVERFLOW);
    EXPECT_EQ(RunThread(&capture), 0xC00000FDu);
    ASSERT_EQ(g_log.size(), 1u);
    EXPECT_EQ(g_log[0], L"SEH: Stack overflow in audio thread (0xC00000FD)");
}

TEST_F(SehWrapperTest, OtherCodesAreLoggedInHex)
{
    g_exception_to_raise = kCustomCode;
    EXPECT_EQ(RunThread(&capture), kCustomCode);
    ASSERT_EQ(g_log.size(), 1u);
    EXPECT_EQ(g_log[0], L"SEH: Exception in audio thread, code=0xE0001234");
}
