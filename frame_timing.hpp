#pragma once

struct FrameTiming
{
    float delta_seconds;
    float fps; // 0 when no time has passed
};

// Timing of a single frame from two GetTickCount64() values.
inline FrameTiming MeasureFrame(unsigned long long previous_ms, unsigned long long current_ms)
{
    const float delta = (current_ms - previous_ms) / 1000.0f;
    return {delta, delta > 0.0f ? 1.0f / delta : 0.0f};
}
