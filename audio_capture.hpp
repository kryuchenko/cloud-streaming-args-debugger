#pragma once

// clang-format off
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
// clang-format on

#include <array>
#include <atomic>
#include <cstddef>
#include <string>

#include <wrl/client.h>

// Pure DSP helpers. Deliberately exposed so unit tests can exercise them
// without bringing up a real WASAPI capture session.
namespace audio_capture::detail
{

struct SampleFormat
{
    WORD tag;
    WORD bps; // size of a sample in memory, which may exceed its precision
    UINT32 channels;
};

SampleFormat ResolveFormat(const WAVEFORMATEX* mix);
bool IsSupported(const SampleFormat& sf);

// Peak of `count` samples, taking every `stride`-th one.
float PeakFloat32(const BYTE* data, UINT32 count, UINT32 stride = 1);
float PeakPcm16(const BYTE* data, UINT32 count, UINT32 stride = 1);
float PeakPcm24(const BYTE* data, UINT32 count, UINT32 stride = 1);
float PeakPcm32(const BYTE* data, UINT32 count, UINT32 stride = 1);
float PeakForFormat(const SampleFormat& sf, const BYTE* data, UINT32 count, UINT32 stride = 1);

// The level meter shows at most the first two channels.
using ChannelPeaks = std::array<float, 2>;

// Peak of each metered channel of an interleaved packet. The data of a silent
// packet is ignored and may be null. Channels the format lacks stay at 0.
ChannelPeaks PacketPeaks(const SampleFormat& sf, const BYTE* data, UINT32 frames, bool silent);

} // namespace audio_capture::detail

// WASAPI microphone capture in shared mode with event-driven pumping on its
// own background thread. The thread body is reached through seh_wrapper.cpp
// so that SEH faults in the audio stack (e.g. device disconnect during
// GetBuffer) can be turned into a logged termination instead of crashing
// the process.
//
// Ownership: the object owns the thread, the event handle and all COM
// interfaces. Destruction calls Stop() — callers usually prefer to call
// Stop() explicitly on shutdown so they can observe any failure.
class AudioCapture
{
  public:
    AudioCapture() = default;
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // Bring up the WASAPI pipeline and spin up the capture thread. Logs and
    // returns false on failure instead of throwing — a missing microphone
    // must not take down the rest of the UI.
    bool Initialize();

    // Cooperatively stop the capture thread. Signals the event, waits for
    // the thread with the given timeout, and (as a last resort) terminates
    // it. Safe to call multiple times and from the destructor.
    void Stop(DWORD timeout_ms = 5000);

    bool IsAvailable() const
    {
        return mic_available_.load();
    }
    // Smoothed peak of one of the first two channels.
    float Level(std::size_t channel) const
    {
        return levels_[channel].load();
    }
    // Number of channels the device delivers.
    UINT32 Channels() const
    {
        return format_.channels;
    }
    const std::wstring& Name() const
    {
        return mic_name_;
    }

    // Entry point invoked by the SEH wrapper in seh_wrapper.cpp.
    // Returns the thread exit code.
    DWORD ThreadMain();

    // The capture thread is ending for good: do not leave the last level on
    // screen. Inline because seh_wrapper.cpp calls it too.
    void OnCaptureLost() noexcept
    {
        mic_available_.store(false);
        ResetLevels();
    }

  private:
    // Returns false when the device is gone and capture cannot continue.
    bool PollOnce();
    void ResetLevels() noexcept
    {
        for (auto& level : levels_)
            level.store(0.f);
    }

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> device_enumerator_;
    Microsoft::WRL::ComPtr<IMMDevice> capture_device_;
    Microsoft::WRL::ComPtr<IAudioClient> audio_client_;
    Microsoft::WRL::ComPtr<IAudioCaptureClient> capture_client_;
    WAVEFORMATEX* mix_format_ = nullptr;
    HANDLE audio_event_ = nullptr;
    HANDLE audio_thread_ = nullptr;
    audio_capture::detail::SampleFormat format_{};
    std::array<std::atomic<float>, 2> levels_{};
    std::atomic<bool> mic_available_{false};
    std::atomic<bool> thread_running_{false};
    std::wstring mic_name_;
};
