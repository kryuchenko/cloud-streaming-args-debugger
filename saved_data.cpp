#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif

#include "saved_data.hpp"

#include <cstdio>

namespace saved_data
{

std::wstring FilePath(const std::wstring& directory)
{
    return directory + L"\\saved_data.txt";
}

SaveResult Save(const std::wstring& directory, long long timestamp, int fps, DWORD& error_code)
{
    error_code = ERROR_SUCCESS;
    if (!CreateDirectoryW(directory.c_str(), nullptr))
    {
        const DWORD err = GetLastError();
        if (err != ERROR_ALREADY_EXISTS)
        {
            error_code = err;
            return SaveResult::DirectoryError;
        }
    }

    FILE* file = nullptr;
    if (_wfopen_s(&file, FilePath(directory).c_str(), L"w, ccs=UTF-8") != 0 || !file)
        return SaveResult::FileError;
    fwprintf(file, L"Timestamp: %lld\nFPS: %d\n", timestamp, fps);
    fclose(file);
    return SaveResult::Ok;
}

bool Read(const std::wstring& directory, std::wstring& contents)
{
    contents.clear();
    FILE* file = nullptr;
    if (_wfopen_s(&file, FilePath(directory).c_str(), L"r, ccs=UTF-8") != 0 || !file)
        return false;
    wchar_t buffer[256];
    while (fgetws(buffer, 256, file))
        contents += buffer;
    fclose(file);
    return true;
}

} // namespace saved_data
