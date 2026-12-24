//
// cli_args_debugger.cpp
//
// Build Requirements:
// ------------------
// 1. Visual Studio 2022 (Community Edition or higher)
//    - Install the following workloads:
//         * "Desktop development with C++"
//         * "Universal Windows Platform development"
// 2. Required components:
//    - Windows 10/11 SDK (latest version)
//    - Visual C++ tools for CMake
// 3. DirectX Dependencies:
//    - DirectX SDK (June 2010) for legacy components, or a modern Windows SDK
//
// Additionally: Place the files qrcodegen.hpp and qrcodegen.cpp (from QrCodeGen by Nayuki)
// in the same directory as this file and add them to your project.
// ------------------

#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif

#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <audioclient.h>
#include <avrt.h> // For AvSetMmThreadCharacteristics
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <d2d1.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwrite.h>
#include <excpt.h> // For SEH exception handling
#include <fstream>
#include <future>
#include <iomanip> // For setw/setfill
#include <knownfolders.h>
#include <mmdeviceapi.h>
#include <mmsystem.h> // For PlaySound
#include <psapi.h>    // For GetProcessMemoryInfo
#include <share.h>    // For _wfsopen share flags
#include <shlobj.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>
#include <wrl/client.h>

// Debug memory leak detection
#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// Safe string functions for buffer overflow prevention
#include <strsafe.h>
#define INITGUID                           // Required by /permissive- for GUID initialization
#include <functiondiscoverykeys_devpkey.h> // For PKEY_Device_FriendlyName
#include <ks.h>                            // For GUID constants
#include <ksmedia.h>                       // For KSDATAFORMAT_SUBTYPE constants
#include <propsys.h>                       // IPropertyStore, PKEY_*
#include <propvarutil.h>                   // PropVariant helpers
#pragma comment(lib, "propsys")            // + linker

// NTSTATUS and RTL_OSVERSIONINFOW are already defined in Windows SDK
// No need to redefine them

// Link with required libraries
#pragma comment(lib, "d2d1")
#pragma comment(lib, "dwrite")
#pragma comment(lib, "d3d11")
#pragma comment(lib, "d3dcompiler")
#pragma comment(lib, "ole32")
#pragma comment(lib, "avrt")
#pragma comment(lib, "user32")  // For window functions
#pragma comment(lib, "shell32") // For SHGetKnownFolderPath
#pragma comment(lib, "gdi32")   // For GDI functions
#pragma comment(lib, "winmm")   // For PlaySound
#pragma comment(lib, "psapi")   // For GetProcessMemoryInfo

// Include QrCodeGen (ensure that qrcodegen.hpp and qrcodegen.cpp are in your project)
#include "qrcodegen.hpp"
using qrcodegen::QrCode;

// Logger lives in log_manager.{hpp,cpp} so multiple translation units (tests,
// seh_wrapper) can link against the same instance.
#include "log_manager.hpp"

// Path/env inspection (executable path, OS version, Wine/Proton, etc.)
#include "path_info.hpp"

// WASAPI microphone capture (owns its own thread, COM objects, and level
// smoothing). See audio_capture.hpp for the public contract.
#include "audio_capture.hpp"

// Use Microsoft::WRL::ComPtr for COM object management
using Microsoft::WRL::ComPtr;

// Helper macro that calls a DirectX function and throws an exception on failure.
#define DX_CALL(expr, msg)                                                                                             \
    do                                                                                                                 \
    {                                                                                                                  \
        auto hr = (expr);                                                                                              \
        if (FAILED(hr))                                                                                                \
            throw std::runtime_error(msg);                                                                             \
    } while (0)

// Helper function: robust conversion from std::wstring to std::string using WideCharToMultiByte (UTF-8)
std::string wstring_to_string(const std::wstring& wstr)
{
    if (wstr.empty())
        return std::string();

    // Use the string length so embedded null characters are preserved
    int size_needed =
        WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);

    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), &strTo[0], size_needed, nullptr,
                        nullptr);

    return strTo;
}

#include "cli_args_display.hpp"
#include "frame_timing.hpp"
#include "layout.hpp"
#include "pager.hpp"
#include "qr_image.hpp"
#include "qr_payload.hpp"
#include "saved_data.hpp"

constexpr const wchar_t* kWindowClassName = L"CloudStreamingArgsDebuggerClass";
constexpr const wchar_t* kWindowCaption = L"Cloud Streaming Args Debugger";

constexpr const wchar_t* kPrompt = L"Commands: args, logs, path, memory, save, read, sound, exit. PgUp, PgDn: pages";

std::int64_t NowMicroseconds()
{
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

D2D1_RECT_F ToRect(const layout::Box& box)
{
    return D2D1::RectF(static_cast<float>(box.x), static_cast<float>(box.y), static_cast<float>(box.right()),
                       static_cast<float>(box.bottom()));
}

// Structures for 3D rendering
struct SimpleVertex
{
    DirectX::XMFLOAT3 position;
    DirectX::XMFLOAT3 color;
};

struct ConstantBufferData
{
    DirectX::XMMATRIX world_view_projection;
};

class ArgumentDebuggerWindow;
LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
ArgumentDebuggerWindow* g_app_instance = nullptr;

// External SEH wrapper function (defined in seh_wrapper.cpp)
// Global function for unhandled exception filter - renamed to avoid conflict
LONG WINAPI AppUnhandledExceptionFilter(EXCEPTION_POINTERS* ep)
{
    Log(L"Unhandled SEH exception: code=0x" + std::to_wstring(ep->ExceptionRecord->ExceptionCode));
    return EXCEPTION_EXECUTE_HANDLER;
}

class ArgumentDebuggerWindow
{
  public:
    ArgumentDebuggerWindow() = default;
    ~ArgumentDebuggerWindow();

    // Throws on failure.
    void Initialize(HINSTANCE h_instance, int cmd_show, const std::vector<std::wstring>& args);
    int RunMessageLoop();
    void OnCharInput(wchar_t ch);
    void OnPageKey(int delta);
    void OnDestroy();
    void UpdateFramePacing();
    bool is_running() const
    {
        return is_running_;
    }

  private:
    void InitializeWindow(HINSTANCE h_instance, int cmd_show);
    void InitializeDevice();
    void CreateDeviceAndSwapChain(UINT width, UINT height);
    void CreateRenderTargetView();
    void CreateD2DResources();
    void CreateShadersAndGeometry();
    void RenderFrame();
    void Cleanup();
    void UpdateRotation(float delta_time);

    // RenderFrame is split into small section methods. RenderFrame itself just
    // orchestrates the sequence; each helper owns one visible region of the UI.
    void UpdateFrameTiming();
    void RenderCube(const layout::Box& box);
    void RenderPanel();
    void CreatePanelLayout(int text_width);
    void RenderInput();
    void RenderQrBitmap();
    void RenderFrameStats();
    void RenderVolumeMeter();
    // Text that does not fit into the box is clipped.
    void DrawString(const std::wstring& text, IDWriteTextFormat* format, const layout::Box& box, ID2D1Brush* brush);
    // Returns false if the D2D device was lost and has been recreated; in that
    // case the caller should skip Present and move on to the next frame.
    bool EndOverlay();
    void PresentFrame();

  private:
    // Update QR code – here we add the FPS synchronization logic.
    void UpdateQrCode(ULONGLONG current_time);
    void CreateQrBitmap(const qr_image::Image& image);

    // Methods for file operations (saving/loading data)
    void SaveData();
    void ReadData();

    // What the panel on the left shows. Only one of them is visible at a time.
    enum class Panel
    {
        Arguments,
        Logs,
        Paths,
        Memory,
        SavedData
    };
    void ShowPanel(Panel panel, const std::wstring& title, const std::wstring& text);
    void ShowArguments();

    void ShowLogs();
    void ShowPaths();

    // Play telephone-like beeps for 1 minute
    void PlayTelephoneBeeps();

    // Show memory usage statistics
    void ShowMemoryStats();

    HWND window_handle_ = nullptr;
    bool is_running_ = true;
    FrameStats frame_stats_;
    FramePacing frame_pacing_ = PacingFor(60, true);
    float rotation_angle_ = 0.0f;
    std::wstring user_input_;
    std::vector<std::wstring> args_;

    std::wstring command_status_;
    Panel panel_ = Panel::Arguments;
    std::wstring panel_title_;
    std::wstring panel_text_;
    ComPtr<IDWriteTextLayout> panel_layout_; // panel_text_ broken into lines
    Pager pager_;
    CliArgsText args_text_;
    std::vector<float> argument_tops_; // position of each argument in panel_layout_
    int panel_line_height_ = 0;
    layout::Screen layout_{};

    // Adding a variable for "synchronized" FPS,
    // which will be the same as what is shown in the QR code.
    int synced_fps_ = 0;

    ULONGLONG last_qr_update_time_ = 0;
    std::future<qr_image::Image> next_qr_; // valid while a QR code is being drawn
    ComPtr<ID2D1Bitmap> qr_bitmap_;

    // Direct2D and DirectWrite objects
    ComPtr<ID2D1Factory> d2d_factory_;
    ComPtr<ID2D1RenderTarget> d2d_render_target_;
    ComPtr<IDWriteFactory> dwrite_factory_;
    ComPtr<IDWriteTextFormat> text_format_;       // Title and headers
    ComPtr<IDWriteTextFormat> prompt_format_;     // Command prompt and status
    ComPtr<IDWriteTextFormat> panel_text_format_; // Arguments, logs and other panels
    ComPtr<IDWriteTextFormat> small_text_format_; // Microphone name

    // D2D Brushes - created once and reused
    ComPtr<ID2D1SolidColorBrush> white_brush_;
    ComPtr<ID2D1SolidColorBrush> green_brush_;
    ComPtr<ID2D1SolidColorBrush> yellow_brush_;
    ComPtr<ID2D1SolidColorBrush> panel_brush_;

    // Direct3D objects
    ComPtr<ID3D11Device> d3d_device_;
    ComPtr<ID3D11DeviceContext> immediate_context_;
    ComPtr<IDXGISwapChain> swap_chain_;
    ComPtr<ID3D11RenderTargetView> d3d_render_target_view_;

    // Shader and geometry objects
    ComPtr<ID3D11Buffer> vertex_buffer_;
    ComPtr<ID3D11Buffer> index_buffer_;
    ComPtr<ID3D11Buffer> constant_buffer_;
    ComPtr<ID3D11InputLayout> vertex_layout_;
    ComPtr<ID3D11VertexShader> vertex_shader_;
    ComPtr<ID3D11PixelShader> pixel_shader_;

    // WASAPI
    AudioCapture audio_capture_; // Owns the WASAPI pipeline and capture thread
};

#ifndef EXCLUDE_MAIN
int WINAPI wWinMain(HINSTANCE h_instance, HINSTANCE, PWSTR, int cmd_show)
{
#ifdef _DEBUG
    // Enable memory leak detection in debug builds
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
    // Break on allocation number (uncomment to debug specific leak)
    // _CrtSetBreakAlloc(123);
#endif

    try
    {
        // Initialize COM once at the start - STA is the safest option for UI thread and D2D
        DX_CALL(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "COM initialization failed");

        // Work in real pixels: a window stretched by the system would blur the
        // QR code. Must be called before the first window is created.
        SetProcessDPIAware();

        InitLogger();
        Log(L"Application start");
        Log(L"wWinMain: entered");

        // Set unhandled exception filter using a regular function
        SetUnhandledExceptionFilter(AppUnhandledExceptionFilter);

        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::vector<std::wstring> args;
        if (argv != nullptr)
        {
            for (int i = 1; i < argc; ++i)
            {
                args.push_back(argv[i]);
            }
            LocalFree(argv);
        }

        int exit_code = 0;
        {
            // Scoped so that the audio thread is stopped and the COM objects
            // are released before CloseLogger() and CoUninitialize() below.
            ArgumentDebuggerWindow debugger_app;
            g_app_instance = &debugger_app;

            debugger_app.Initialize(h_instance, cmd_show, args);
            exit_code = debugger_app.RunMessageLoop();
        }

        Log(L"Application exit, code = " + std::to_wstring(exit_code));
        Log(L"wWinMain: leaving, exitCode=" + std::to_wstring(exit_code));

        CloseLogger();
        CoUninitialize();
        return exit_code;
    }
    catch (const std::exception& ex)
    {
        std::wstring wstr(ex.what(), ex.what() + strlen(ex.what()));
        Log(L"Unhandled C++ exception");
        Log(L"FATAL: " + wstr);

        CloseLogger();

        MessageBoxA(nullptr, ex.what(), "Initialization Error", MB_OK | MB_ICONERROR);
        return -1;
    }
}
#endif // EXCLUDE_MAIN

ArgumentDebuggerWindow::~ArgumentDebuggerWindow()
{
    // Also runs when Initialize() throws: the window can outlive this object,
    // so WindowProc must stop using it.
    if (g_app_instance == this)
        g_app_instance = nullptr;

    audio_capture_.Stop();
    Cleanup();
}

void ArgumentDebuggerWindow::Initialize(HINSTANCE h_instance, int cmd_show, const std::vector<std::wstring>& args)
{
    args_ = args;
    args_text_ = BuildCliArgsText(args_);
    ShowArguments();
    InitializeWindow(h_instance, cmd_show);
    InitializeDevice();
}

// Called at the start and whenever the display mode changes.
void ArgumentDebuggerWindow::UpdateFramePacing()
{
    // Skip VSync under Wine/Proton — blocking Present on Wine can starve the
    // whole message loop, producing reported FPS in the single digits.
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const bool is_wine = ntdll && GetProcAddress(ntdll, "wine_get_version");

    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    const bool known = EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) != FALSE;
    frame_pacing_ = PacingFor(known ? mode.dmDisplayFrequency : 0, !is_wine);
    Log(L"Frame pacing: display " + std::to_wstring(known ? mode.dmDisplayFrequency : 0) + L" Hz, sync interval " +
        std::to_wstring(frame_pacing_.sync_interval));
}

int ArgumentDebuggerWindow::RunMessageLoop()
{
    Log(L"RunMessageLoop: started");
    MSG msg = {};
    int exit_code = 0;
    UpdateFramePacing();
    timeBeginPeriod(1); // otherwise Sleep() can take up to 16 ms longer
    std::int64_t frame_start_us = NowMicroseconds() - frame_pacing_.min_frame_us;

    while (is_running_)
    {
        bool hadMsg = false;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            hadMsg = true;
            if (msg.message == WM_QUIT)
            {
                Log(L"WM_QUIT received, wParam=" + std::to_wstring(msg.wParam));
                exit_code = static_cast<int>(msg.wParam);
                is_running_ = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        // WM_DESTROY has already released the graphics resources, so there must
        // be no further frame once we are asked to stop.
        if (!is_running_)
            break;

        if (!hadMsg)
        {
            // Log only once every 10 seconds to avoid bloating the log file
            static ULONGLONG t0 = GetTickCount64();
            ULONGLONG now = GetTickCount64();
            if (now - t0 > 10000)
            {
                Log(L"RunMessageLoop: idle");
                t0 = now;
            }
        }

        const std::int64_t next_frame_us = frame_start_us + frame_pacing_.min_frame_us;
        while ((frame_start_us = NowMicroseconds()) < next_frame_us)
            Sleep(static_cast<DWORD>((next_frame_us - frame_start_us) / 1000));

        try
        {
            RenderFrame();
        }
        catch (const std::exception& ex)
        {
            // Safe string conversion with bounds checking
            size_t msgLen = strnlen_s(ex.what(), 1024); // Limit to 1KB
            std::wstring wideMsg;
            if (msgLen > 0)
            {
                wideMsg = std::wstring(ex.what(), ex.what() + msgLen);
            }
            Log(L"Render error: " + wideMsg);
            MessageBoxA(window_handle_, ex.what(), "Render error", MB_ICONERROR);
            exit_code = 1;
            break;
        }
        catch (...)
        {
            Log(L"Unknown exception in render loop - terminating");
            MessageBoxW(window_handle_, L"Unknown error occurred", L"Error", MB_ICONERROR);
            exit_code = 1;
            break;
        }
    }

    timeEndPeriod(1);
    Log(L"RunMessageLoop: finished");
    return exit_code;
}

// Keyboard input handling: added support for "save", "read" and "logs" commands
void ArgumentDebuggerWindow::OnCharInput(wchar_t ch)
{
    if (ch == VK_RETURN)
    {
        if (_wcsicmp(user_input_.c_str(), L"exit") == 0)
        {
            Log(L"Command: exit");
            PostQuitMessage(0);
            is_running_ = false;
        }
        else if (_wcsicmp(user_input_.c_str(), L"args") == 0)
        {
            Log(L"Command: args");
            ShowArguments();
            command_status_.clear();
        }
        else if (_wcsicmp(user_input_.c_str(), L"save") == 0)
        {
            Log(L"Command: save");
            SaveData();
        }
        else if (_wcsicmp(user_input_.c_str(), L"read") == 0)
        {
            Log(L"Command: read");
            ReadData();
        }
        else if (_wcsicmp(user_input_.c_str(), L"logs") == 0)
        {
            Log(L"Command: logs");
            // `logs` and `path` typed again return to the arguments.
            if (panel_ == Panel::Logs)
            {
                ShowArguments();
                command_status_ = L"Logs disabled.";
            }
            else
            {
                ShowLogs();
            }
        }
        else if (_wcsicmp(user_input_.c_str(), L"path") == 0)
        {
            Log(L"Command: path");
            if (panel_ == Panel::Paths)
            {
                ShowArguments();
                command_status_ = L"File paths disabled.";
            }
            else
            {
                ShowPaths();
                command_status_ = L"File paths enabled.";
            }
        }
        else if (_wcsicmp(user_input_.c_str(), L"sound") == 0)
        {
            Log(L"Command: sound");
            command_status_ = L"Playing low-frequency beeps (300Hz) for 1 minute...";
            PlayTelephoneBeeps();
        }
        else if (_wcsicmp(user_input_.c_str(), L"memory") == 0)
        {
            Log(L"Command: memory");
            ShowMemoryStats();
        }
        else
        {
            command_status_ = L"Unknown command.";
        }
        user_input_.clear();
    }
    else if (ch == VK_BACK)
    {
        if (!user_input_.empty())
            user_input_.pop_back();
    }
    else if (ch == VK_ESCAPE)
    {
        Log(L"Escape pressed, exiting");
        PostQuitMessage(0);
        is_running_ = false;
    }
    else if (ch >= L' ') // ignore other control characters (Tab, Ctrl+letter)
    {
        user_input_ += ch;
    }
}

void ArgumentDebuggerWindow::OnPageKey(int delta)
{
    pager_.Turn(delta, GetTickCount64());
}

void ArgumentDebuggerWindow::OnDestroy()
{
    Log(L"Window destroy event");

    is_running_ = false;
    audio_capture_.Stop();
    Cleanup();
    PostQuitMessage(0);
}

void ArgumentDebuggerWindow::InitializeWindow(HINSTANCE h_instance, int /*cmd_show*/)
{
    Log(L"InitializeWindow: registering class");
    // Register and create the window.
    WNDCLASS wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = h_instance;
    wc.lpszClassName = kWindowClassName;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);

    if (!RegisterClass(&wc))
        throw std::runtime_error("Failed to register window class.");

    int screen_width = GetSystemMetrics(SM_CXSCREEN);
    int screen_height = GetSystemMetrics(SM_CYSCREEN);

    window_handle_ = CreateWindowEx(WS_EX_TOPMOST, kWindowClassName, kWindowCaption, WS_POPUP, 0, 0, screen_width,
                                    screen_height, nullptr, nullptr, h_instance, nullptr);

    if (!window_handle_)
        throw std::runtime_error("Failed to create window.");

    Log(L"InitializeWindow: HWND=" + std::to_wstring(reinterpret_cast<uintptr_t>(window_handle_)));

    ShowWindow(window_handle_, SW_SHOWMAXIMIZED);
}

void ArgumentDebuggerWindow::InitializeDevice()
{
    RECT rc;
    GetClientRect(window_handle_, &rc);
    UINT width = rc.right - rc.left;
    UINT height = rc.bottom - rc.top;

    CreateDeviceAndSwapChain(width, height);
    CreateRenderTargetView();
    CreateD2DResources();
    CreateShadersAndGeometry();
    audio_capture_.Initialize();
}

void ArgumentDebuggerWindow::CreateDeviceAndSwapChain(UINT width, UINT height)
{
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = width;
    sd.BufferDesc.Height = height;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHARED;
    sd.OutputWindow = window_handle_;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    // Enable debug layer for better diagnostics in debug builds
#ifdef _DEBUG
    UINT create_flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_DEBUG;
#else
    UINT create_flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#endif

    DX_CALL(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, create_flags, nullptr, 0,
                                          D3D11_SDK_VERSION, &sd, swap_chain_.GetAddressOf(),
                                          d3d_device_.GetAddressOf(), nullptr, immediate_context_.GetAddressOf()),
            "Failed to create Direct3D device and swap chain.");
}

void ArgumentDebuggerWindow::CreateRenderTargetView()
{
    ComPtr<ID3D11Texture2D> back_buffer;
    DX_CALL(swap_chain_->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(back_buffer.GetAddressOf())),
            "Failed to get back buffer.");
    DX_CALL(d3d_device_->CreateRenderTargetView(back_buffer.Get(), nullptr, d3d_render_target_view_.GetAddressOf()),
            "Failed to create render target view.");
}

void ArgumentDebuggerWindow::CreateD2DResources()
{
    // Create the Direct2D factory.
    DX_CALL(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, D2D1_FACTORY_OPTIONS{},
                              d2d_factory_.ReleaseAndGetAddressOf()),
            "Failed to create Direct2D factory.");

    // Get the DXGI surface from the swap chain.
    ComPtr<IDXGISurface> dxgi_surface;
    DX_CALL(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&dxgi_surface)), "Failed to get DXGI surface.");

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f,
        96.0f); // one Direct2D unit is one pixel
    DX_CALL(d2d_factory_->CreateDxgiSurfaceRenderTarget(dxgi_surface.Get(), &props,
                                                        d2d_render_target_.ReleaseAndGetAddressOf()),
            "Failed to create Direct2D render target.");

    const D2D1_SIZE_U size = d2d_render_target_->GetPixelSize();
    layout_ = layout::Compute(static_cast<int>(size.width), static_cast<int>(size.height));

    // The bitmap belongs to the previous render target, draw it again.
    qr_bitmap_.Reset();
    last_qr_update_time_ = 0;

    DX_CALL(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                reinterpret_cast<IUnknown**>(dwrite_factory_.ReleaseAndGetAddressOf())),
            "Failed to create DirectWrite factory.");
    const auto create_format = [this](const wchar_t* font, float font_size, ComPtr<IDWriteTextFormat>& format)
    {
        DX_CALL(dwrite_factory_->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                  DWRITE_FONT_STRETCH_NORMAL, font_size * layout_.scale, L"en-us",
                                                  format.ReleaseAndGetAddressOf()),
                "Failed to create text format.");
    };
    create_format(L"Arial", 24.0f, text_format_);
    create_format(L"Arial", 16.0f, prompt_format_);
    create_format(L"Consolas", 16.0f, panel_text_format_);
    create_format(L"Consolas", 12.0f, small_text_format_);
    // Break anywhere: long values without spaces must not run out of the panel.
    panel_text_format_->SetWordWrapping(DWRITE_WORD_WRAPPING_CHARACTER);
    // Whole pixels, so that a page always starts exactly at a line.
    panel_line_height_ = static_cast<int>(std::ceil(20.0f * layout_.scale));
    const float line_height = static_cast<float>(panel_line_height_);
    panel_text_format_->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line_height, line_height * 0.8f);
    panel_layout_.Reset();
    small_text_format_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    small_text_format_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);

    // Create brushes once during initialization
    DX_CALL(d2d_render_target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),
                                                      white_brush_.ReleaseAndGetAddressOf()),
            "Failed to create white brush.");
    DX_CALL(d2d_render_target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Green),
                                                      green_brush_.ReleaseAndGetAddressOf()),
            "Failed to create green brush.");
    DX_CALL(d2d_render_target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Yellow),
                                                      yellow_brush_.ReleaseAndGetAddressOf()),
            "Failed to create yellow brush.");
    DX_CALL(d2d_render_target_->CreateSolidColorBrush(D2D1::ColorF(0.07f, 0.07f, 0.07f),
                                                      panel_brush_.ReleaseAndGetAddressOf()),
            "Failed to create panel brush.");
}

void ArgumentDebuggerWindow::CreateShadersAndGeometry()
{
    // Vertex shader source code.
    constexpr const char vs_src[] = "cbuffer ConstantBuffer : register(b0) {"
                                    "    matrix WorldViewProjection;"
                                    "};"
                                    "struct VS_INPUT { float3 Pos : POSITION; float3 Color : COLOR; };"
                                    "struct PS_INPUT { float4 Pos : SV_POSITION; float3 Color : COLOR; };"
                                    "PS_INPUT VSMain(VS_INPUT input) {"
                                    "    PS_INPUT output;"
                                    "    output.Pos = mul(float4(input.Pos, 1.0f), WorldViewProjection);"
                                    "    output.Color = input.Color;"
                                    "    return output;"
                                    "}";

    // Pixel shader source code.
    constexpr const char ps_src[] = "struct PS_INPUT { float4 Pos : SV_POSITION; float3 Color : COLOR; };"
                                    "float4 PSMain(PS_INPUT input) : SV_Target {"
                                    "    return float4(input.Color, 1.0f);"
                                    "}";

    ComPtr<ID3DBlob> vs_blob, ps_blob, error_blob;
    DX_CALL(D3DCompile(vs_src, sizeof(vs_src) - 1, nullptr, nullptr, nullptr, "VSMain", "vs_4_0", 0, 0,
                       vs_blob.GetAddressOf(), error_blob.GetAddressOf()),
            "Failed to compile vertex shader.");
    DX_CALL(D3DCompile(ps_src, sizeof(ps_src) - 1, nullptr, nullptr, nullptr, "PSMain", "ps_4_0", 0, 0,
                       ps_blob.GetAddressOf(), error_blob.GetAddressOf()),
            "Failed to compile pixel shader.");

    DX_CALL(d3d_device_->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr,
                                            vertex_shader_.GetAddressOf()),
            "Failed to create vertex shader.");
    DX_CALL(d3d_device_->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr,
                                           pixel_shader_.GetAddressOf()),
            "Failed to create pixel shader.");

    // Define input layout.
    std::array<D3D11_INPUT_ELEMENT_DESC, 2> layout_desc = {
        {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
         {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
    DX_CALL(d3d_device_->CreateInputLayout(layout_desc.data(), static_cast<UINT>(layout_desc.size()),
                                           vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(),
                                           vertex_layout_.GetAddressOf()),
            "Failed to create input layout.");
    immediate_context_->IASetInputLayout(vertex_layout_.Get());

    // Define vertices (cube).
    std::array<SimpleVertex, 8> vertices = {
        {// Front face
         {DirectX::XMFLOAT3(-1.0f, 1.0f, -1.0f), DirectX::XMFLOAT3(1.0f, 0.0f, 0.0f)},
         {DirectX::XMFLOAT3(1.0f, 1.0f, -1.0f), DirectX::XMFLOAT3(0.0f, 1.0f, 0.0f)},
         {DirectX::XMFLOAT3(1.0f, -1.0f, -1.0f), DirectX::XMFLOAT3(0.0f, 0.0f, 1.0f)},
         {DirectX::XMFLOAT3(-1.0f, -1.0f, -1.0f), DirectX::XMFLOAT3(1.0f, 1.0f, 0.0f)},
         // Back face
         {DirectX::XMFLOAT3(-1.0f, 1.0f, 1.0f), DirectX::XMFLOAT3(1.0f, 0.0f, 1.0f)},
         {DirectX::XMFLOAT3(1.0f, 1.0f, 1.0f), DirectX::XMFLOAT3(0.0f, 1.0f, 1.0f)},
         {DirectX::XMFLOAT3(1.0f, -1.0f, 1.0f), DirectX::XMFLOAT3(1.0f, 1.0f, 1.0f)},
         {DirectX::XMFLOAT3(-1.0f, -1.0f, 1.0f), DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f)}}};

    // Create vertex buffer.
    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = static_cast<UINT>(sizeof(SimpleVertex) * vertices.size());
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init_data = {};
    init_data.pSysMem = vertices.data();
    DX_CALL(d3d_device_->CreateBuffer(&bd, &init_data, vertex_buffer_.GetAddressOf()),
            "Failed to create vertex buffer.");

    // Define indices.
    std::array<WORD, 36> indices = {
        {0, 1, 2, 2, 3, 0, 4, 7, 6, 6, 5, 4, 4, 0, 3, 3, 7, 4, 1, 5, 6, 6, 2, 1, 4, 5, 1, 1, 0, 4, 3, 2, 6, 6, 7, 3}};
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = static_cast<UINT>(sizeof(WORD) * indices.size());
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    init_data.pSysMem = indices.data();
    DX_CALL(d3d_device_->CreateBuffer(&bd, &init_data, index_buffer_.GetAddressOf()), "Failed to create index buffer.");

    // Create constant buffer.
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = sizeof(ConstantBufferData);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = 0;
    DX_CALL(d3d_device_->CreateBuffer(&bd, nullptr, constant_buffer_.GetAddressOf()),
            "Failed to create constant buffer.");
}

void ArgumentDebuggerWindow::UpdateQrCode(ULONGLONG current_time)
{
    // The code is drawn on another thread: it takes longer than a frame and
    // would make the cube stutter.
    if (next_qr_.valid())
    {
        if (next_qr_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        CreateQrBitmap(next_qr_.get()); // rethrows an error from the thread
    }

    // Update the QR code once every 5 seconds, but replace the first one, which
    // has no FPS yet, after a second.
    const ULONGLONG interval = synced_fps_ == 0 ? 1000 : 5000;
    if (last_qr_update_time_ != 0 && current_time - last_qr_update_time_ < interval)
        return;
    last_qr_update_time_ = current_time;

    time_t unix_time = time(nullptr);
    // Get the integer value of FPS.
    int fps_for_qr = static_cast<int>(std::lround(frame_stats_.Fps()));

    // Save this value for synchronized file output.
    synced_fps_ = fps_for_qr;

    // Create the string for the QR code
    std::vector<std::string> utf8_args;
    utf8_args.reserve(args_.size());
    for (const auto& arg : args_)
        utf8_args.push_back(wstring_to_string(arg));
    std::string qr_data = qr_payload::Build(static_cast<long long>(unix_time), fps_for_qr, utf8_args);

    next_qr_ =
        std::async(std::launch::async, [data = std::move(qr_data), max_size = layout_.qr.width]
                   { return qr_image::Render(QrCode::encodeText(data.c_str(), QrCode::Ecc::MEDIUM), max_size); });
}

void ArgumentDebuggerWindow::CreateQrBitmap(const qr_image::Image& image)
{
    const bool first = !qr_bitmap_;
    qr_bitmap_.Reset();
    if (image.size == 0)
        return;
    if (first)
        Log(L"QR code ready, " + std::to_wstring(image.size) + L" px");

    D2D1_BITMAP_PROPERTIES bitmapProperties = {};
    bitmapProperties.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    bitmapProperties.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    bitmapProperties.dpiX = 96.0f;
    bitmapProperties.dpiY = 96.0f;

    const UINT32 size = static_cast<UINT32>(image.size);
    DX_CALL(d2d_render_target_->CreateBitmap(D2D1::SizeU(size, size), image.pixels.data(),
                                             size * static_cast<UINT32>(sizeof(uint32_t)), &bitmapProperties,
                                             qr_bitmap_.GetAddressOf()),
            "Failed to create QR code bitmap.");
}

void ArgumentDebuggerWindow::RenderFrame()
{
    UpdateFrameTiming();
    RenderCube(layout_.cube);

    d2d_render_target_->BeginDraw();
    UpdateQrCode(GetTickCount64());

    DrawString(kWindowCaption, text_format_.Get(), layout_.title, white_brush_.Get());
    RenderPanel();
    RenderInput();
    RenderQrBitmap();
    RenderFrameStats();
    RenderVolumeMeter();

    if (!EndOverlay()) // device lost → D2D resources already recreated
        return;

    PresentFrame();
}

void ArgumentDebuggerWindow::UpdateFrameTiming()
{
    // The rotation follows real time, so the cube jumps after a pause instead
    // of hiding it.
    UpdateRotation(frame_stats_.Add(NowMicroseconds()));
}

void ArgumentDebuggerWindow::RenderCube(const layout::Box& box)
{
    FLOAT clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    immediate_context_->ClearRenderTargetView(d3d_render_target_view_.Get(), clear_color);
    immediate_context_->OMSetRenderTargets(1, d3d_render_target_view_.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp{};
    vp.TopLeftX = static_cast<float>(box.x);
    vp.TopLeftY = static_cast<float>(box.y);
    vp.Width = static_cast<float>(box.width);
    vp.Height = static_cast<float>(box.height);
    vp.MaxDepth = 1.0f;
    immediate_context_->RSSetViewports(1, &vp);

    UINT stride = sizeof(SimpleVertex);
    UINT offset = 0;
    immediate_context_->IASetVertexBuffers(0, 1, vertex_buffer_.GetAddressOf(), &stride, &offset);
    immediate_context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R16_UINT, 0);
    immediate_context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    using namespace DirectX;
    XMMATRIX world = XMMatrixRotationY(rotation_angle_);
    XMVECTOR eye = XMVectorSet(0.0f, 2.0f, -5.0f, 0.0f);
    XMVECTOR at = XMVectorSet(0.0f, 0.0f, 0.0f, 0.0f);
    XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    XMMATRIX view = XMMatrixLookAtLH(eye, at, up);
    // Tangents of the largest angles between the view axis and a corner of the
    // cube over a full turn, with a 5% border: the cube fills its box and is
    // never cut off.
    constexpr float kHorizontalTan = 0.2923f * 1.05f;
    constexpr float kVerticalTan = 0.3272f * 1.05f;
    const float aspect = vp.Width / vp.Height;
    const float half_fov = std::atan((std::max)(kVerticalTan, kHorizontalTan / aspect));
    XMMATRIX proj = XMMatrixPerspectiveFovLH(2.0f * half_fov, aspect, 0.01f, 100.0f);

    ConstantBufferData cb_data;
    cb_data.world_view_projection = XMMatrixTranspose(world * view * proj);
    immediate_context_->UpdateSubresource(constant_buffer_.Get(), 0, nullptr, &cb_data, 0, 0);

    immediate_context_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    immediate_context_->VSSetConstantBuffers(0, 1, constant_buffer_.GetAddressOf());
    immediate_context_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    immediate_context_->DrawIndexed(36, 0, 0);
}

void ArgumentDebuggerWindow::DrawString(const std::wstring& text, IDWriteTextFormat* format, const layout::Box& box,
                                        ID2D1Brush* brush)
{
    d2d_render_target_->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, ToRect(box), brush,
                                 D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// Breaks the text of the panel into lines, once per text.
void ArgumentDebuggerWindow::CreatePanelLayout(int text_width)
{
    DX_CALL(dwrite_factory_->CreateTextLayout(panel_text_.c_str(), static_cast<UINT32>(panel_text_.size()),
                                              panel_text_format_.Get(), static_cast<float>(text_width), 0.0f,
                                              panel_layout_.ReleaseAndGetAddressOf()),
            "Failed to create text layout.");

    argument_tops_.clear();
    if (panel_ != Panel::Arguments)
        return;
    for (const size_t start : args_text_.starts)
    {
        float x = 0.0f;
        float y = 0.0f;
        DWRITE_HIT_TEST_METRICS metrics = {};
        DX_CALL(panel_layout_->HitTestTextPosition(static_cast<UINT32>(start), FALSE, &x, &y, &metrics),
                "Failed to locate an argument.");
        argument_tops_.push_back(y);
    }
}

void ArgumentDebuggerWindow::RenderPanel()
{
    const auto px = [this](int units) { return static_cast<int>(units * layout_.scale); };
    const layout::Box& box = layout_.panel;
    d2d_render_target_->FillRectangle(ToRect(box), panel_brush_.Get());

    // Numbers of the arguments have their own column, so that the following
    // lines of a long argument are indented.
    const size_t digits = std::to_wstring(args_.size()).size();
    const int number_width = panel_ == Panel::Arguments ? px(9 * static_cast<int>(digits) + 10) : 0;
    const int left = box.x + px(8);
    const int text_x = left + number_width;
    const int right = box.right() - px(8);
    if (!panel_layout_)
        CreatePanelLayout(right - text_x);

    DWRITE_TEXT_METRICS metrics = {};
    DX_CALL(panel_layout_->GetMetrics(&metrics), "Failed to measure text.");
    const int lines = static_cast<int>(metrics.lineCount);
    const int lines_per_page = (std::max)(1, (box.height - 2 * px(8)) / panel_line_height_);
    const int pages = (std::max)(1, (lines + lines_per_page - 1) / lines_per_page);
    const int page = pager_.Update(pages, GetTickCount64(), !user_input_.empty());

    std::wstring title = panel_title_;
    if (pages > 1)
        title += L", page " + std::to_wstring(page + 1) + L" of " + std::to_wstring(pages);
    DrawString(title, text_format_.Get(), layout_.header, green_brush_.Get());

    const layout::Box view = {left, box.y + px(8), right - left, lines_per_page * panel_line_height_};
    const int text_y = view.y - FirstLineOfPage(page, lines, lines_per_page) * panel_line_height_;
    d2d_render_target_->PushAxisAlignedClip(ToRect(view), D2D1_ANTIALIAS_MODE_ALIASED);
    d2d_render_target_->DrawTextLayout(D2D1::Point2F(static_cast<float>(text_x), static_cast<float>(text_y)),
                                       panel_layout_.Get(), white_brush_.Get());
    for (size_t i = 0; i < argument_tops_.size(); ++i)
    {
        const int y = text_y + static_cast<int>(std::lround(argument_tops_[i]));
        if (y + panel_line_height_ <= view.y || y >= view.bottom())
            continue;
        std::wstring number = std::to_wstring(i + 1);
        number.insert(0, digits - number.size(), L' ');
        DrawString(number, panel_text_format_.Get(), {left, y, number_width, panel_line_height_}, yellow_brush_.Get());
    }
    d2d_render_target_->PopAxisAlignedClip();
}

void ArgumentDebuggerWindow::RenderInput()
{
    DrawString(command_status_, prompt_format_.Get(), layout_.status, white_brush_.Get());
    DrawString(kPrompt, prompt_format_.Get(), layout_.prompt, yellow_brush_.Get());
    DrawString(L"> " + user_input_ + L"_", text_format_.Get(), layout_.input, green_brush_.Get());
}

void ArgumentDebuggerWindow::RenderQrBitmap()
{
    if (!qr_bitmap_)
        return;
    // One bitmap pixel per screen pixel, right-aligned in its box.
    const int size = static_cast<int>(qr_bitmap_->GetPixelSize().width);
    const layout::Box box = {layout_.qr.right() - size, layout_.qr.y, size, size};
    d2d_render_target_->DrawBitmap(qr_bitmap_.Get(), ToRect(box), 1.0f,
                                   D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
}

// The longest gap tells whether this program itself has paused. A cube that
// stutters while the gap stays small points at the stream; repeated or skipped
// frame numbers show it in a recording.
void ArgumentDebuggerWindow::RenderFrameStats()
{
    const std::wstring text = std::to_wstring(std::lround(frame_stats_.Fps())) + L" FPS  max " +
                              std::to_wstring(frame_stats_.MaxGapMs()) + L" ms/5s  #" +
                              std::to_wstring(frame_stats_.FrameCount());
    DrawString(text, prompt_format_.Get(), layout_.stats, white_brush_.Get());
}

void ArgumentDebuggerWindow::RenderVolumeMeter()
{
    if (!audio_capture_.IsAvailable())
    {
        DrawString(L"No microphone detected", prompt_format_.Get(), layout_.microphone, yellow_brush_.Get());
        return;
    }
    const std::wstring& name = audio_capture_.Name();
    DrawString(L"Mic: " + (name.empty() ? L"<unknown>" : name), small_text_format_.Get(), layout_.microphone,
               white_brush_.Get());

    const auto px = [this](int units) { return static_cast<int>(units * layout_.scale); };
    const int bar_width = px(30);
    const int spacing = px(16);
    const int label_height = px(28);

    // One bar per channel. With more than two channels only the first two are
    // shown, numbered, because they need not be left and right.
    const UINT32 channels = audio_capture_.Channels();
    const int bars = channels >= 2 ? 2 : 1;
    const wchar_t* const labels[2] = {channels == 1 ? L"M" : channels == 2 ? L"L" : L"1", channels == 2 ? L"R" : L"2"};
    const layout::Box& box = layout_.meter;
    for (int i = 0; i < bars; ++i)
    {
        const int x = box.right() - (bars - i) * bar_width - (bars - 1 - i) * spacing;
        DrawString(labels[i], text_format_.Get(), {x, box.y, bar_width, label_height}, yellow_brush_.Get());

        const D2D1_RECT_F bar = ToRect({x, box.y + label_height, bar_width, box.height - label_height});
        const float level = (std::min)(audio_capture_.Level(static_cast<size_t>(i)), 1.0f);
        d2d_render_target_->DrawRectangle(bar, white_brush_.Get(), 2.0f);
        d2d_render_target_->FillRectangle(
            D2D1::RectF(bar.left, bar.bottom - (bar.bottom - bar.top) * level, bar.right, bar.bottom),
            green_brush_.Get());
    }
}

bool ArgumentDebuggerWindow::EndOverlay()
{
    HRESULT hr = d2d_render_target_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        Log(L"Device lost detected, recreating D2D resources");
        CreateD2DResources();
        return false;
    }
    if (FAILED(hr))
        throw std::runtime_error("Failed to end Direct2D draw.");
    return true;
}

void ArgumentDebuggerWindow::PresentFrame()
{
    static ULONGLONG lastFpsLogTime = 0;
    ULONGLONG currentTime = GetTickCount64();
    if (currentTime - lastFpsLogTime > 5000)
    {
        Log(L"RenderFrame: Present FPS=" + std::to_wstring(std::lround(frame_stats_.Fps())) + L", max gap " +
            std::to_wstring(frame_stats_.MaxGapMs()) + L" ms, frame " + std::to_wstring(frame_stats_.FrameCount()));
        lastFpsLogTime = currentTime;
    }

    HRESULT hr = swap_chain_->Present(frame_pacing_.sync_interval, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
    {
        Log(L"Device removed/reset detected, recreating all graphics resources");
        CreateDeviceAndSwapChain(static_cast<UINT>(d2d_render_target_->GetSize().width),
                                 static_cast<UINT>(d2d_render_target_->GetSize().height));
        CreateRenderTargetView();
        CreateD2DResources();
        CreateShadersAndGeometry();
        return;
    }
    if (FAILED(hr))
        throw std::runtime_error("Failed to present frame.");
}

void ArgumentDebuggerWindow::UpdateRotation(float delta_time)
{
    rotation_angle_ += delta_time * DirectX::XM_PIDIV4; // a full turn takes 8 seconds
}

// Audio capture (WASAPI pipeline, thread, SEH wrapper) lives in

void ArgumentDebuggerWindow::Cleanup()
{
    Log(L"Cleanup started");

    // The audio pipeline is owned by `audio_capture_` and released either by
    // its Stop() in OnDestroy or by its destructor.

    // Reset all graphics ComPtr objects to automatically release resources.
    vertex_shader_.Reset();
    pixel_shader_.Reset();
    vertex_layout_.Reset();
    constant_buffer_.Reset();
    vertex_buffer_.Reset();
    index_buffer_.Reset();
    d3d_render_target_view_.Reset();
    swap_chain_.Reset();
    immediate_context_.Reset();
    d3d_device_.Reset();
    text_format_.Reset();
    prompt_format_.Reset();
    panel_layout_.Reset();
    panel_text_format_.Reset();
    small_text_format_.Reset();
    dwrite_factory_.Reset();
    d2d_render_target_.Reset();
    d2d_factory_.Reset();
    qr_bitmap_.Reset();
    white_brush_.Reset();
    green_brush_.Reset();
    yellow_brush_.Reset();
    panel_brush_.Reset();

    Log(L"Cleanup finished");
}

// Replaces the contents of the panel on the left.
void ArgumentDebuggerWindow::ShowPanel(Panel panel, const std::wstring& title, const std::wstring& text)
{
    panel_ = panel;
    panel_title_ = title;
    panel_text_ = text;
    panel_layout_.Reset();
    pager_.Reset(panel == Panel::Logs); // the newest log lines are at the end
}

void ArgumentDebuggerWindow::ShowArguments()
{
    ShowPanel(Panel::Arguments, BuildCliHeaderText(args_), args_text_.text);
}

// Shows the last 100 lines of the log file.
void ArgumentDebuggerWindow::ShowLogs()
{
    // File is already open for writing, so use _wfsopen with _SH_DENYNO flag
    // to explicitly allow both reading and writing from different handles
    FILE* log_file = _wfsopen(g_logPath.c_str(), L"r, ccs=UTF-16LE", _SH_DENYNO);
    if (!log_file)
    {
        command_status_ = L"Log file not found.";
        return;
    }

    // Ensure all pending writes are flushed to the file before reading
    fflush(g_log_file);

    // Skip BOM if present
    wint_t first_char = fgetwc(log_file);
    if (first_char != 0xFEFF)
    {
        // Not a BOM, rewind to start of file
        fseek(log_file, 0, SEEK_SET);
    }

    // Read all lines from the file first into a circular buffer of last 100 lines
    const size_t maxLines = 100;
    std::vector<std::wstring> lastLines;
    lastLines.reserve(maxLines);

    wchar_t buffer[1024];
    while (fgetws(buffer, 1024, log_file))
    {
        if (lastLines.size() >= maxLines)
        {
            // Remove oldest line at the beginning
            lastLines.erase(lastLines.begin());
        }
        // Add new line at the end
        lastLines.push_back(buffer);
    }

    // Now build the output string with only the last 100 lines
    std::wstring text;
    for (const auto& line : lastLines)
        text += line;
    ShowPanel(Panel::Logs, L"Log File Contents", text);

    fclose(log_file);
    command_status_ = L"Log file loaded (last 100 lines).";
}

// Method for saving data (timestamp and FPS) to %APPDATA%\CloudStreamingArgsDebugger\saved_data.txt
void ArgumentDebuggerWindow::SaveData()
{
    PWSTR appdata_path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata_path);
    if (FAILED(hr))
    {
        command_status_ = L"Error retrieving AppData path.";
        Log(L"SaveData: Error retrieving AppData path, hr = " + std::to_wstring(hr));
        return;
    }
    const std::wstring directory = std::wstring(appdata_path) + L"\\CloudStreamingArgsDebugger";
    CoTaskMemFree(appdata_path);

    DWORD error_code = ERROR_SUCCESS;
    // synced_fps_ is the value shown in the QR code.
    switch (saved_data::Save(directory, static_cast<long long>(time(nullptr)), synced_fps_, error_code))
    {
    case saved_data::SaveResult::Ok:
        command_status_ = L"Data saved successfully.";
        Log(L"SaveData: Data saved successfully to " + saved_data::FilePath(directory));
        break;
    case saved_data::SaveResult::DirectoryError:
        command_status_ = L"Error creating directory.";
        Log(L"SaveData: Error creating directory, code = " + std::to_wstring(error_code));
        break;
    case saved_data::SaveResult::FileError:
        command_status_ = L"Error opening file for writing.";
        Log(L"SaveData: Error opening file for writing: " + saved_data::FilePath(directory));
        break;
    }
}

// Method for loading data from %APPDATA%\CloudStreamingArgsDebugger\saved_data.txt
void ArgumentDebuggerWindow::ReadData()
{
    PWSTR appdata_path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata_path);
    if (FAILED(hr))
    {
        command_status_ = L"Error retrieving AppData path.";
        Log(L"ReadData: Error retrieving AppData path, hr = " + std::to_wstring(hr));
        return;
    }
    const std::wstring directory = std::wstring(appdata_path) + L"\\CloudStreamingArgsDebugger";
    CoTaskMemFree(appdata_path);

    std::wstring text;
    if (saved_data::Read(directory, text))
    {
        ShowPanel(Panel::SavedData, L"Save File Contents", text);
        command_status_ = L"Data loaded successfully.";
        Log(L"ReadData: Data loaded successfully from " + saved_data::FilePath(directory));
    }
    else
    {
        command_status_ = L"File not found.";
        Log(L"ReadData: File not found: " + saved_data::FilePath(directory));
    }
}

void ArgumentDebuggerWindow::ShowPaths()
{
    std::wstring text;
    for (const auto& [label, value] : path_info::Collect())
        text += label + value + L"\n";
    ShowPanel(Panel::Paths, L"File Paths", text);
}

void ArgumentDebuggerWindow::PlayTelephoneBeeps() // Name kept for compatibility
{
    // Create a separate thread to play beeps so UI doesn't freeze
    std::thread beepThread(
        []()
        {
            // Low-frequency continuous beep pattern
            const int beepFrequency = 300;   // 300Hz - lower tone
            const int beepDuration = 2000;   // 2 seconds beep
            const int pauseDuration = 2000;  // 2 seconds pause
            const int totalDuration = 60000; // 1 minute total

            DWORD startTime = GetTickCount();

            while (GetTickCount() - startTime < totalDuration)
            {
                // Single long beep
                Beep(beepFrequency, beepDuration);

                // Pause
                Sleep(pauseDuration);
            }
        });

    // Detach thread so it runs independently
    beepThread.detach();
}

void ArgumentDebuggerWindow::ShowMemoryStats()
{
    try
    {
        PROCESS_MEMORY_COUNTERS_EX pmc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc)))
        {
            // Format memory statistics
            std::wstring stats;
            stats += L"=== MEMORY STATISTICS ===\n";
            stats += L"Working Set (RAM): " + std::to_wstring(pmc.WorkingSetSize / 1024 / 1024) + L" MB\n";
            stats += L"Peak Working Set: " + std::to_wstring(pmc.PeakWorkingSetSize / 1024 / 1024) + L" MB\n";
            stats += L"Private Bytes: " + std::to_wstring(pmc.PrivateUsage / 1024 / 1024) + L" MB\n";
            stats += L"Virtual Memory: " + std::to_wstring(pmc.PagefileUsage / 1024 / 1024) + L" MB\n";
            stats += L"Peak Virtual: " + std::to_wstring(pmc.PeakPagefileUsage / 1024 / 1024) + L" MB\n";

            // Get system memory info
            MEMORYSTATUSEX memInfo;
            memInfo.dwLength = sizeof(MEMORYSTATUSEX);
            if (GlobalMemoryStatusEx(&memInfo))
            {
                stats += L"\n=== SYSTEM MEMORY ===\n";
                stats += L"Total RAM: " + std::to_wstring(memInfo.ullTotalPhys / 1024 / 1024) + L" MB\n";
                stats += L"Available RAM: " + std::to_wstring(memInfo.ullAvailPhys / 1024 / 1024) + L" MB\n";
                stats += L"Memory Load: " + std::to_wstring(memInfo.dwMemoryLoad) + L"%\n";
            }

            // Add runtime information
            ULONGLONG uptime = GetTickCount64();
            stats += L"\n=== RUNTIME ===\n";
            stats += L"Uptime: " + std::to_wstring(uptime / 1000) + L" seconds\n";

            ShowPanel(Panel::Memory, L"Memory Statistics", stats);

            command_status_ = L"Memory statistics displayed.";
            Log(L"Memory stats: WorkingSet=" + std::to_wstring(pmc.WorkingSetSize / 1024 / 1024) + L"MB");
        }
        else
        {
            command_status_ = L"Failed to get memory statistics.";
            Log(L"Failed to get process memory info");
        }
    }
    catch (...)
    {
        command_status_ = L"Error getting memory statistics.";
        Log(L"Exception in ShowMemoryStats");
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
    case WM_CREATE:
        Log(L"WM_CREATE");
        break;
    case WM_CHAR:
        Log(L"WM_CHAR: \"" + std::wstring(1, static_cast<wchar_t>(wparam)) + L"\"");
        if (g_app_instance && g_app_instance->is_running())
            g_app_instance->OnCharInput(static_cast<wchar_t>(wparam));
        break;
    case WM_KEYDOWN:
        if ((wparam == VK_PRIOR || wparam == VK_NEXT) && g_app_instance && g_app_instance->is_running())
            g_app_instance->OnPageKey(wparam == VK_NEXT ? 1 : -1);
        break;
    case WM_DISPLAYCHANGE:
        if (g_app_instance && g_app_instance->is_running())
            g_app_instance->UpdateFramePacing();
        break;
    case WM_DESTROY:
        Log(L"WM_DESTROY");
        if (g_app_instance)
            g_app_instance->OnDestroy();
        return 0;
    default:
        return DefWindowProc(hwnd, message, wparam, lparam);
    }
    return 0;
}