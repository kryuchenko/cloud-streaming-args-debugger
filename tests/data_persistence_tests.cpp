#include "../saved_data.hpp"

#include <climits>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>

using saved_data::SaveResult;

class SavedDataTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        root_ = std::filesystem::temp_directory_path() / (L"csad_test_" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(root_);
        std::filesystem::create_directory(root_);
        directory_ = (root_ / L"\x0434\x0430\x043D").wstring(); // not created yet
    }

    void TearDown() override
    {
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }

    // Writes the file as the application would find it: UTF-8 without a BOM.
    void WriteRaw(const std::string& utf8)
    {
        std::filesystem::create_directory(directory_);
        std::ofstream(std::filesystem::path(saved_data::FilePath(directory_)), std::ios::binary) << utf8;
    }

    std::filesystem::path root_;
    std::wstring directory_;
    DWORD error_ = ERROR_SUCCESS;
    std::wstring contents_;
};

TEST_F(SavedDataTest, SaveCreatesDirectoryAndReadReturnsTheText)
{
    ASSERT_EQ(saved_data::Save(directory_, 1700000000, 144, error_), SaveResult::Ok);
    ASSERT_TRUE(saved_data::Read(directory_, contents_));
    EXPECT_EQ(contents_, L"Timestamp: 1700000000\nFPS: 144\n");
}

TEST_F(SavedDataTest, SaveOverwritesThePreviousFile)
{
    ASSERT_EQ(saved_data::Save(directory_, LLONG_MAX, INT_MAX, error_), SaveResult::Ok);
    ASSERT_EQ(saved_data::Save(directory_, 1, 0, error_), SaveResult::Ok);
    ASSERT_TRUE(saved_data::Read(directory_, contents_));
    EXPECT_EQ(contents_, L"Timestamp: 1\nFPS: 0\n");
}

TEST_F(SavedDataTest, SaveReportsWhyTheDirectoryCannotBeCreated)
{
    const std::wstring nested = directory_ + L"\\missing\\child";
    EXPECT_EQ(saved_data::Save(nested, 1, 60, error_), SaveResult::DirectoryError);
    EXPECT_EQ(error_, static_cast<DWORD>(ERROR_PATH_NOT_FOUND));
}

TEST_F(SavedDataTest, SaveReportsWhenTheFileCannotBeOpened)
{
    // A directory in place of the file.
    std::filesystem::create_directories(saved_data::FilePath(directory_));
    EXPECT_EQ(saved_data::Save(directory_, 1, 60, error_), SaveResult::FileError);
}

TEST_F(SavedDataTest, ReadOfAMissingFileClearsOldContents)
{
    contents_ = L"old";
    EXPECT_FALSE(saved_data::Read(directory_, contents_));
    EXPECT_TRUE(contents_.empty());
}

TEST_F(SavedDataTest, ReadKeepsLinesAroundTheBufferSize)
{
    // Read() uses a buffer of 256 characters, including the terminator.
    for (const size_t length : {254, 255, 256, 257, 600})
    {
        WriteRaw(std::string(length, 'x') + "\nend");
        ASSERT_TRUE(saved_data::Read(directory_, contents_));
        EXPECT_EQ(contents_, std::wstring(length, L'x') + L"\nend") << length;
    }
}

TEST_F(SavedDataTest, ReadDecodesUtf8)
{
    WriteRaw("\xD0\x96\xF0\x9F\x8E\xAE");
    ASSERT_TRUE(saved_data::Read(directory_, contents_));
    EXPECT_EQ(contents_, L"\x0416\xD83C\xDFAE");
}
