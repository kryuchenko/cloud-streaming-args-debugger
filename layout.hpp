#pragma once

#include <algorithm>

// Screen layout in whole pixels. Free of Windows headers so that it can be
// tested for every resolution without a window.
namespace layout
{

struct Box
{
    int x;
    int y;
    int width;
    int height;

    int right() const
    {
        return x + width;
    }
    int bottom() const
    {
        return y + height;
    }
};

struct Screen
{
    float scale; // 1 at 1024x768 and below, grows with the resolution

    // Left column.
    Box title;
    Box header;
    Box panel;
    Box status;
    Box prompt;
    Box input;

    // Right column.
    Box qr;
    Box stats;
    Box cube;
    Box meter;
    Box microphone;
};

inline Screen Compute(int width, int height)
{
    Screen s{};
    s.scale = (std::max)(1.0f, (std::min)(width / 1024.0f, height / 768.0f));
    const auto px = [&s](int units) { return static_cast<int>(units * s.scale + 0.5f); };

    const int margin = px(20);
    const int gap = px(24);

    // 340 is the largest code we draw (77 modules and the quiet zone) at 4
    // pixels per module, which stays readable in a compressed video stream.
    const int side = (std::min)({px(340), (width - 2 * margin - gap) / 2, height * 6 / 10});
    const int left_width = width - 2 * margin - gap - side;
    const int right_x = width - margin - side;

    s.title = {margin, margin, left_width, px(32)};
    s.header = {margin, margin + px(34), left_width, px(32)};
    s.input = {margin, height - margin - px(34), left_width, px(34)};
    s.prompt = {margin, s.input.y - px(46), left_width, px(42)};
    s.status = {margin, s.prompt.y - px(46), left_width, px(42)};
    const int panel_y = s.header.bottom() + px(4);
    s.panel = {margin, panel_y, left_width, s.status.y - px(8) - panel_y};

    s.qr = {right_x, margin, side, side};
    s.microphone = {right_x, height - margin - px(22), side, px(22)};
    s.stats = {right_x, s.qr.bottom() + px(8), side, px(22)};
    const int middle_y = s.stats.bottom() + px(4);
    const int middle_height = s.microphone.y - px(8) - middle_y;
    const int meter_width = px(80);
    const int meter_height = (std::min)(middle_height, px(190));
    s.meter = {width - margin - meter_width, middle_y + middle_height - meter_height, meter_width, meter_height};
    s.cube = {right_x, middle_y, side - meter_width - px(16), middle_height};
    return s;
}

} // namespace layout
