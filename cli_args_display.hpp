#pragma once

#include <cstddef>
#include <cwctype>
#include <string>
#include <vector>

inline std::wstring BuildCliHeaderText(const std::vector<std::wstring>& args)
{
    return args.empty() ? L"No arguments were received." : L"Arguments: " + std::to_wstring(args.size());
}

// Makes the exact contents of an argument visible. Quotes are added only where
// its limits would be unclear: when it is empty, starts or ends with white
// space, or is itself quoted. Control characters become the symbols that
// Unicode has for them, for example U+240A for a line feed, so they cannot be
// mistaken for a backslash sequence in the argument.
inline std::wstring FormatCliArgument(const std::wstring& arg)
{
    std::wstring text;
    for (const wchar_t ch : arg)
    {
        if (ch < 0x20)
            text += static_cast<wchar_t>(0x2400 + ch);
        else if (ch == 0x7F)
            text += static_cast<wchar_t>(0x2421);
        else
            text += ch;
    }
    const bool quote = arg.empty() || std::iswspace(arg.front()) || std::iswspace(arg.back()) ||
                       (arg.front() == L'"' && arg.back() == L'"');
    return quote ? L"\"" + text + L"\"" : text;
}

struct CliArgsText
{
    std::wstring text;               // one argument per line
    std::vector<std::size_t> starts; // position of each argument in `text`
};

inline CliArgsText BuildCliArgsText(const std::vector<std::wstring>& args)
{
    CliArgsText result;
    for (const auto& arg : args)
    {
        if (!result.starts.empty())
            result.text += L'\n';
        result.starts.push_back(result.text.size());
        result.text += FormatCliArgument(arg);
    }
    return result;
}
