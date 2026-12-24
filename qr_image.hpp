#pragma once

#include "third_party/qrcodegen/qrcodegen.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace qr_image
{

// Light border that scanners need around the code, in modules.
constexpr int kQuietZone = 4;

struct Image
{
    int size = 0; // width and height; 0 if the code does not fit
    std::vector<std::uint32_t> pixels;
};

// Draws the code with its quiet zone at the largest whole number of pixels per
// module that fits into max_size.
inline Image Render(const qrcodegen::QrCode& qr, int max_size)
{
    const int modules = qr.getSize() + 2 * kQuietZone;
    const int module_pixels = max_size / modules;
    Image image;
    if (module_pixels < 1)
        return image;

    image.size = modules * module_pixels;
    image.pixels.reserve(static_cast<std::size_t>(image.size) * image.size);
    for (int y = 0; y < image.size; ++y)
    {
        for (int x = 0; x < image.size; ++x)
        {
            // getModule() is false, that is light, outside of the code.
            const bool dark = qr.getModule(x / module_pixels - kQuietZone, y / module_pixels - kQuietZone);
            image.pixels.push_back(dark ? 0xff000000u : 0xffffffffu);
        }
    }
    return image;
}

} // namespace qr_image
