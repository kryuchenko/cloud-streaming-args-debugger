#pragma once

#include <string>
#include <windows.h>

// The file behind the `save` and `read` commands: a timestamp and the FPS shown
// in the QR code.
namespace saved_data
{

enum class SaveResult
{
    Ok,
    DirectoryError, // the directory does not exist and cannot be created
    FileError       // the file cannot be opened for writing
};

std::wstring FilePath(const std::wstring& directory);

// Creates `directory` (one level) if needed and overwrites the file. On
// DirectoryError `error_code` receives the Win32 error.
SaveResult Save(const std::wstring& directory, long long timestamp, int fps, DWORD& error_code);

// Replaces `contents` with the text of the file. Returns false and leaves
// `contents` empty if the file cannot be opened.
bool Read(const std::wstring& directory, std::wstring& contents);

} // namespace saved_data
