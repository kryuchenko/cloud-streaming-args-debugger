#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif

#include "audio_capture.hpp"

// clang-format off
#include <windows.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <propsys.h>
#include <propvarutil.h>
// clang-format on

#include <cstdint>
#include <stdexcept>

#include "log_manager.hpp"

#pragma comment(lib, "ole32")
#pragma comment(lib, "avrt")
#pragma comment(lib, "propsys")

using Microsoft::WRL::ComPtr;

// Forward declaration of the SEH-guarded thread entry that hands control
// back to AudioCapture::ThreadMain via static_cast on the parameter.
extern "C" DWORD WINAPI RawAudioThreadWithSEH(LPVOID param) noexcept;

// Helper for DX_CALL-style throw on HRESULT failure. Duplicates the macro
// from cli_args_debugger.cpp to keep this TU independent.
#define AC_CALL(expr, msg)                                                                                             \
    do                                                                                                                 \
    {                                                                                                                  \
        HRESULT _hr = (expr);                                                                                          \
        if (FAILED(_hr))                                                                                               \
            throw std::runtime_error(msg);                                                                             \
    } while (0)

namespace audio_capture::detail
{

// Resolve the tag of WAVEFORMATEXTENSIBLE, falling back to the base WAVEFORMATEX
// fields for plain PCM/IEEE_FLOAT streams. wValidBitsPerSample is not used: it
// is only the precision. Samples take wBitsPerSample in memory with the valid
// bits at the top, so 24 bits in a 32-bit container read as 32-bit PCM.
SampleFormat ResolveFormat(const WAVEFORMATEX* mix)
{
    SampleFormat sf{mix->wFormatTag, mix->wBitsPerSample, mix->nChannels};

    if (sf.tag == WAVE_FORMAT_EXTENSIBLE)
    {
        if (mix->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        {
            auto* wfex = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix);
            if (IsEqualGUID(wfex->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT))
                sf.tag = WAVE_FORMAT_IEEE_FLOAT;
            else if (IsEqualGUID(wfex->SubFormat, KSDATAFORMAT_SUBTYPE_PCM))
                sf.tag = WAVE_FORMAT_PCM;
            else
                Log(L"Unknown SubFormat GUID in WAVE_FORMAT_EXTENSIBLE");
        }
        else
        {
            Log(L"WAVE_FORMAT_EXTENSIBLE with invalid cbSize: " + std::to_wstring(mix->cbSize));
            sf.tag = WAVE_FORMAT_PCM;
        }
    }
    if (sf.channels == 0)
    {
        Log(L"Invalid channel count: 0");
        sf.channels = 1;
    }
    return sf;
}

float PeakFloat32(const BYTE* data, UINT32 count, UINT32 stride)
{
    float peak = 0.f;
    const auto* samples = reinterpret_cast<const float*>(data);
    for (UINT32 i = 0; i < count; ++i)
    {
        float v = samples[static_cast<size_t>(i) * stride];
        if (v < 0)
            v = -v;
        if (v > peak)
            peak = v;
    }
    return peak;
}

float PeakPcm16(const BYTE* data, UINT32 count, UINT32 stride)
{
    float peak = 0.f;
    const auto* samples = reinterpret_cast<const int16_t*>(data);
    for (UINT32 i = 0; i < count; ++i)
    {
        float v = samples[static_cast<size_t>(i) * stride] / 32768.0f;
        if (v < 0)
            v = -v;
        if (v > peak)
            peak = v;
    }
    return peak;
}

float PeakPcm24(const BYTE* data, UINT32 count, UINT32 stride)
{
    float peak = 0.f;
    const auto* p = reinterpret_cast<const uint8_t*>(data);
    for (UINT32 i = 0; i < count; ++i)
    {
        const uint8_t* s = p + static_cast<size_t>(i) * stride * 3;
        int32_t sample = (s[0] << 8) | (s[1] << 16) | (s[2] << 24);
        sample >>= 8;
        float v = sample / 8388608.0f;
        if (v < 0)
            v = -v;
        if (v > peak)
            peak = v;
    }
    return peak;
}

float PeakPcm32(const BYTE* data, UINT32 count, UINT32 stride)
{
    float peak = 0.f;
    const auto* samples = reinterpret_cast<const int32_t*>(data);
    for (UINT32 i = 0; i < count; ++i)
    {
        float v = samples[static_cast<size_t>(i) * stride] / 2147483648.0f;
        if (v < 0)
            v = -v;
        if (v > peak)
            peak = v;
    }
    return peak;
}

bool IsSupported(const SampleFormat& sf)
{
    if (sf.tag == WAVE_FORMAT_IEEE_FLOAT)
        return sf.bps == 32;
    return sf.tag == WAVE_FORMAT_PCM && (sf.bps == 16 || sf.bps == 24 || sf.bps == 32);
}

float PeakForFormat(const SampleFormat& sf, const BYTE* data, UINT32 count, UINT32 stride)
{
    if (!IsSupported(sf))
        return 0.f;
    if (sf.tag == WAVE_FORMAT_IEEE_FLOAT)
        return PeakFloat32(data, count, stride);
    if (sf.bps == 16)
        return PeakPcm16(data, count, stride);
    if (sf.bps == 24)
        return PeakPcm24(data, count, stride);
    return PeakPcm32(data, count, stride);
}

ChannelPeaks PacketPeaks(const SampleFormat& sf, const BYTE* data, UINT32 frames, bool silent)
{
    ChannelPeaks peaks{};
    if (silent || !data)
        return peaks;
    const size_t sample_bytes = sf.bps / 8;
    for (size_t channel = 0; channel < peaks.size() && channel < sf.channels; ++channel)
        peaks[channel] = PeakForFormat(sf, data + channel * sample_bytes, frames, sf.channels);
    return peaks;
}

} // namespace audio_capture::detail

AudioCapture::~AudioCapture()
{
    Stop();

    capture_client_.Reset();
    audio_client_.Reset();
    capture_device_.Reset();
    device_enumerator_.Reset();

    if (mix_format_)
    {
        CoTaskMemFree(mix_format_);
        mix_format_ = nullptr;
    }
}

bool AudioCapture::Initialize()
{
    try
    {
        AC_CALL(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&device_enumerator_)),
                "IMMDeviceEnumerator failed");
        AC_CALL(device_enumerator_->GetDefaultAudioEndpoint(eCapture, eConsole, capture_device_.GetAddressOf()),
                "No default capture device");

        ComPtr<IPropertyStore> store;
        AC_CALL(capture_device_->OpenPropertyStore(STGM_READ, &store), "OpenPropertyStore failed");
        PROPVARIANT pv;
        PropVariantInit(&pv);
        AC_CALL(store->GetValue(PKEY_Device_FriendlyName, &pv), "GetValue(FriendlyName) failed");
        mic_name_ = pv.vt == VT_LPWSTR ? pv.pwszVal : L"Unknown microphone";
        PropVariantClear(&pv);

        mic_available_ = true;

        AC_CALL(capture_device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                          reinterpret_cast<void**>(audio_client_.GetAddressOf())),
                "IAudioClient activate failed");

        AC_CALL(audio_client_->GetMixFormat(&mix_format_), "GetMixFormat failed");
        format_ = audio_capture::detail::ResolveFormat(mix_format_);
        if (!audio_capture::detail::IsSupported(format_))
            Log(L"Unsupported audio format, level stays at 0: tag=" + std::to_wstring(format_.tag) + L", bps=" +
                std::to_wstring(format_.bps));

        // 100ms buffer for smoother level visualisation.
        REFERENCE_TIME buf_dur = 100 * 10000;
        AC_CALL(audio_client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, buf_dur, 0,
                                          mix_format_, nullptr),
                "AudioClient init failed");
        AC_CALL(audio_client_->GetService(IID_PPV_ARGS(&capture_client_)), "GetService(IAudioCaptureClient)");

        audio_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!audio_event_)
            throw std::runtime_error("Failed to create audio event");
        audio_client_->SetEventHandle(audio_event_);

        thread_running_.store(true);
        audio_thread_ = CreateThread(nullptr, 0, RawAudioThreadWithSEH, this, 0, nullptr);
        if (!audio_thread_)
        {
            thread_running_.store(false);
            throw std::runtime_error("CreateThread failed for audio capture");
        }

        Log(L"Microphone initialized successfully");
        return true;
    }
    catch (const std::exception& ex)
    {
        Log(L"Microphone initialization failed: " + std::wstring(ex.what(), ex.what() + strlen(ex.what())));
        mic_available_ = false;
        return false;
    }
}

void AudioCapture::Stop(DWORD timeout_ms)
{
    thread_running_.store(false);
    if (audio_event_)
        SetEvent(audio_event_);

    if (audio_thread_)
    {
        DWORD wait_result = WaitForSingleObject(audio_thread_, timeout_ms);
        if (wait_result == WAIT_TIMEOUT)
        {
            Log(L"WARNING: Audio thread did not terminate gracefully, forcing termination");
            TerminateThread(audio_thread_, 0);
        }
        CloseHandle(audio_thread_);
        audio_thread_ = nullptr;
    }

    if (audio_event_)
    {
        CloseHandle(audio_event_);
        audio_event_ = nullptr;
    }

    if (audio_client_)
    {
        try
        {
            audio_client_->Stop();
            Log(L"Audio client stopped");
        }
        catch (...)
        {
            Log(L"Exception stopping audio client");
        }
    }
}

DWORD AudioCapture::ThreadMain()
{
    // Each thread needs its own COM apartment.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
        return 0;

    HANDLE mm_handle = nullptr;
    try
    {
        DWORD task_index = 0;
        mm_handle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);
        if (!mm_handle)
            Log(L"Warning: AvSetMmThreadCharacteristicsW failed");

        hr = audio_client_->Start();
        bool device_ok = SUCCEEDED(hr);
        if (device_ok)
            Log(L"Audio capture thread started");
        else
            Log(L"Audio capture failed to start, hr=" + std::to_wstring(hr));

        while (device_ok && thread_running_.load())
        {
            DWORD wait = WaitForSingleObject(audio_event_, 200);
            if (wait == WAIT_TIMEOUT)
            {
                ResetLevels(); // nothing is arriving, do not freeze the meter
                static ULONGLONG last_timeout_log = 0;
                ULONGLONG now = GetTickCount64();
                if (now - last_timeout_log > 30000)
                {
                    Log(L"Audio thread: timeout (normal)");
                    last_timeout_log = now;
                }
            }
            else if (wait != WAIT_OBJECT_0)
            {
                Log(L"Audio thread: wait failed, code=" + std::to_wstring(wait));
            }

            device_ok = PollOnce();
        }

        audio_client_->Stop();
        Log(L"Audio capture thread stopped");
    }
    catch (const std::exception& ex)
    {
        Log(L"Audio thread exception: " + std::wstring(ex.what(), ex.what() + strlen(ex.what())));
    }
    catch (...)
    {
        Log(L"Audio thread: unknown exception");
    }
    OnCaptureLost();

    if (mm_handle)
        AvRevertMmThreadCharacteristics(mm_handle);
    CoUninitialize();
    return 0;
}

bool AudioCapture::PollOnce()
{
    const auto device_lost = [](HRESULT result)
    { return result == AUDCLNT_E_DEVICE_INVALIDATED || result == AUDCLNT_E_SERVICE_NOT_RUNNING; };

    try
    {
        if (!thread_running_.load() || !capture_client_)
            return true;

        UINT32 pkt_len = 0;
        HRESULT hr = capture_client_->GetNextPacketSize(&pkt_len);
        if (FAILED(hr))
        {
            Log(L"PollMicrophone: Initial GetNextPacketSize failed, hr=0x" + std::to_wstring(hr));
            ResetLevels();
            return !device_lost(hr);
        }
        if (pkt_len == 0)
            return true;

        while (pkt_len > 0)
        {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = capture_client_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr))
            {
                Log(L"PollMicrophone: GetBuffer failed, hr=0x" + std::to_wstring(hr));
                ResetLevels();
                return !device_lost(hr);
            }

            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            if (frames == 0 || (!data && !silent))
            {
                Log(L"PollMicrophone: Invalid buffer — data=" + std::wstring(data ? L"valid" : L"NULL") + L", frames=" +
                    std::to_wstring(frames));
                capture_client_->ReleaseBuffer(frames);
                break;
            }

            const auto peaks = audio_capture::detail::PacketPeaks(format_, data, frames, silent);
            for (size_t i = 0; i < peaks.size(); ++i)
                levels_[i].store(levels_[i].load() * 0.5f + peaks[i] * 0.5f);

            if (!thread_running_.load())
            {
                Log(L"PollMicrophone: Thread signaled to exit, breaking");
                capture_client_->ReleaseBuffer(frames);
                break;
            }

            hr = capture_client_->ReleaseBuffer(frames);
            if (FAILED(hr))
            {
                Log(L"PollMicrophone: ReleaseBuffer failed, hr=0x" + std::to_wstring(hr));
                ResetLevels();
                return !device_lost(hr);
            }

            if (!thread_running_.load())
            {
                Log(L"PollMicrophone: Thread signaled to exit before next packet");
                break;
            }

            hr = capture_client_->GetNextPacketSize(&pkt_len);
            if (FAILED(hr))
            {
                Log(L"PollMicrophone: GetNextPacketSize failed after processing, hr=0x" + std::to_wstring(hr));
                ResetLevels();
                return !device_lost(hr);
            }
        }
    }
    catch (const std::exception& ex)
    {
        Log(L"PollMicrophone exception: " + std::wstring(ex.what(), ex.what() + strlen(ex.what())));
    }
    catch (...)
    {
        Log(L"PollMicrophone: unknown exception");
    }
    return true;
}
