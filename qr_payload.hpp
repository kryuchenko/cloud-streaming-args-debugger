#pragma once

#include <algorithm>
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

inline std::string JsonString(const std::string& text)
{
    constexpr char kHex[] = "0123456789abcdef";
    std::string json = "\"";
    for (const char ch : text)
    {
        const auto byte = static_cast<unsigned char>(ch);
        if (ch == '"' || ch == '\\')
        {
            json += '\\';
            json += ch;
        }
        else if (byte < 0x20)
        {
            json += "\\u00";
            json += kHex[byte >> 4];
            json += kHex[byte & 0xF];
        }
        else
        {
            json += ch;
        }
    }
    return json + "\"";
}

namespace detail
{

// Payload with the first `count` arguments, where arguments longer than `limit`
// bytes are shortened if that saves space.
inline std::string Serialize(const std::string& head, const std::vector<std::string>& args, std::size_t count,
                             std::size_t limit)
{
    bool cut = count < args.size();
    std::string json;
    for (std::size_t i = 0; i < count; ++i)
    {
        std::string item = JsonString(args[i]);
        if (args[i].size() > limit)
        {
            const std::string shortened = "{\"cut\":" + JsonString(TruncateUtf8(args[i], limit)) +
                                          ",\"bytes\":" + std::to_string(args[i].size()) + "}";
            if (shortened.size() < item.size())
            {
                item = shortened;
                cut = true;
            }
        }
        json += (i == 0 ? "" : ",") + item;
        if (json.size() > kMaxBytes)
            break; // does not fit anyway
    }
    return head + ";argc=" + std::to_string(args.size()) + ";cut=" + (cut ? "1" : "0") + ";argv=[" + json + "]";
}

} // namespace detail

// Builds "t=<unix time>;f=<fps>;v=2;argc=<count>;cut=<0|1>;argv=<JSON array>"
// from UTF-8 arguments. The array is the rest of the payload; arguments may
// contain semicolons.
//
// If the arguments do not fit, cut=1 and the longest ones are replaced by
// {"cut":"<beginning>","bytes":<full size>}. If that is not enough, arguments
// are left out from the end and the array is shorter than argc.
inline std::string Build(long long unix_time, int fps, const std::vector<std::string>& args)
{
    const std::string head = "t=" + std::to_string(unix_time) + ";f=" + std::to_string(fps) + ";v=2";
    const auto fits = [&](std::size_t count, std::size_t limit)
    { return detail::Serialize(head, args, count, limit).size() <= kMaxBytes; };
    // Largest value from `low`, which is known to fit, to `high`.
    const auto largest = [](std::size_t low, std::size_t high, const auto& predicate)
    {
        while (low < high)
        {
            const std::size_t middle = low + (high - low + 1) / 2;
            if (predicate(middle))
                low = middle;
            else
                high = middle - 1;
        }
        return low;
    };

    // Keep as many arguments as possible with at least this much of each, then
    // give the long ones all the space that is left.
    constexpr std::size_t kMinLimit = 16;
    const std::size_t count =
        largest(0, args.size(), [&](std::size_t candidate) { return fits(candidate, kMinLimit); });
    std::size_t longest = kMinLimit;
    for (const auto& arg : args)
        longest = (std::max)(longest, arg.size());
    const std::size_t limit =
        largest(kMinLimit, longest, [&](std::size_t candidate) { return fits(count, candidate); });
    return detail::Serialize(head, args, count, limit);
}

} // namespace qr_payload
