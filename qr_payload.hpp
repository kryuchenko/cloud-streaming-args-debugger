#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace qr_payload
{

// Capacity of QR code version 15 (77 modules) at error correction level MEDIUM
// in byte mode. Larger codes exist, but on a 1024x768 screen their modules
// become too small to read from a compressed video stream.
constexpr std::size_t kMaxBytes = 412;

// Longest prefix of `text` that fits in `max_bytes` without splitting a UTF-8
// sequence.
inline std::string TruncateUtf8(const std::string& text, std::size_t max_bytes)
{
    if (text.size() <= max_bytes)
        return text;
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
        --end;
    return text.substr(0, end);
}

// Builds "t=<unix time>;f=<fps>[;args=<arg> <arg> ...]" from UTF-8 arguments.
// Arguments that do not fit are cut, and the field becomes
// ";args_total=<bytes>;args_cut=<prefix>" so a reader can tell it is partial.
inline std::string Build(long long unix_time, int fps, const std::vector<std::string>& args)
{
    std::string payload = "t=" + std::to_string(unix_time) + ";f=" + std::to_string(fps);
    if (args.empty())
        return payload;

    std::string joined;
    for (const auto& arg : args)
        joined += arg + " ";

    const std::string full = payload + ";args=" + joined;
    if (full.size() <= kMaxBytes)
        return full;

    payload += ";args_total=" + std::to_string(joined.size()) + ";args_cut=";
    return payload + TruncateUtf8(joined, kMaxBytes - payload.size());
}

} // namespace qr_payload
