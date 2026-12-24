# Cloud Streaming Args Debugger

[![Build and Test](https://github.com/kryuchenko/cloud-streaming-args-debugger/actions/workflows/build.yml/badge.svg)](https://github.com/kryuchenko/cloud-streaming-args-debugger/actions/workflows/build.yml)

This is a Windows application designed for debugging command-line arguments in cloud streaming environments. It displays arguments in a full-screen window with a rotating 3D cube and a QR code that updates with the current timestamp, FPS, and the arguments passed. Perfect for troubleshooting cloud gaming and streaming application launches.

## Download

[**Latest release**](https://github.com/kryuchenko/cloud-streaming-args-debugger/releases/latest/download/cloud-streaming-args-debugger.zip) ([all releases](https://github.com/kryuchenko/cloud-streaming-args-debugger/releases)). It is a single 64-bit executable that does not need the Visual C++ Redistributable.

Builds of the main branch and of pull requests are attached to their runs on the [Actions](https://github.com/kryuchenko/cloud-streaming-args-debugger/actions/workflows/build.yml) page (GitHub sign-in required).

## What It Does

- **Displays Command-Line Arguments:** Shows any arguments you pass to the program, one per line and numbered, exactly as received: tokens and other secrets are **not** hidden. Quotes mark empty arguments and spaces at the ends; control characters are shown as symbols such as ␊. Long lists turn pages every 8 seconds or with PgUp and PgDn.
- **3D Cube Animation:** Renders a rotating cube using Direct3D 11. Uneven rotation makes freezes visible. The line above it shows the average FPS, the longest pause between two frames of this program in the last 5 seconds, and the frame number. If the cube stutters while the longest pause stays small, the program itself did not stop and the cause is further down: the stream, the network or the player.
- **QR Code:** Generates and displays a QR code with the current UNIX time, FPS, and your arguments (updates every 5 seconds). It holds up to 412 bytes, so that it can still be read from a compressed video stream at 1024x768. See [QR code contents](#qr-code-contents).
- **Keyboard Input:** Type a command and press Enter. `logs`, `path`, `memory` and `read` show their output in place of the arguments; `args` brings the arguments back. `exit` (or Escape) closes the app.

## QR Code Contents

```
t=1700000000;f=60;v=2;argc=3;cut=0;argv=["--title","My Game",""]
```

| Field | Meaning |
|---|---|
| `t` | UNIX time in seconds |
| `f` | average FPS |
| `v` | format version, 2 |
| `argc` | number of arguments received |
| `cut` | 1 if some arguments are shortened or missing |
| `argv` | JSON array, always the last field; it can contain semicolons |

If the arguments do not fit, the longest ones are replaced by `{"cut":"<beginning>","bytes":<full size in UTF-8>}`. If that is not enough, arguments are left out from the end and the array is shorter than `argc`. Earlier versions had a field `args` with the arguments separated by spaces.

## Screenshot

Check out a preview of the application:

![Cloud Streaming Args Debugger Screenshot](images/screenshot.jpg)

## How to Build

1. **Requirements:**
   - **Visual Studio 2022:** Install the "Desktop development with C++" and "Universal Windows Platform development" workloads.
   - **Windows SDK:** Latest version is recommended.
   - **DirectX:** Use either the DirectX SDK (June 2010) or a modern Windows SDK.
   - **QrCodeGen Library:** Download `qrcodegen.hpp` and `qrcodegen.cpp` from [QrCodeGen by Nayuki](https://github.com/nayuki/QR-Code-generator) and place them in the same folder as the source file, or run `scripts/fetch-qrcodegen.ps1`, which downloads the version used by CI.
   - **vcpkg (for tests):** Optional, needed to install GoogleTest for running unit tests.

2. **Setup:**
   - Create a new C++ project in Visual Studio.
   - Add `cli_args_debugger.cpp`, `qrcodegen.hpp`, and `qrcodegen.cpp` to your project. (Note: The main source file retains its original name for compatibility)
   - Build the project (the code uses pragma directives to link the required DirectX libraries).

3. **Command Line Build:**
   
   Using MSBuild/Visual Studio:
   ```bash
   # Create build directory
   mkdir build

   # Compile with MSVC
   cl /O2 /MT /EHsc /std:c++20 /permissive- /I. /DUNICODE /D_UNICODE ^
      cli_args_debugger.cpp audio_capture.cpp log_manager.cpp path_info.cpp saved_data.cpp seh_wrapper.cpp qrcodegen.cpp ^
      /Fe:build/ArgumentDebugger.exe ^
      /Fo:build/ ^
      /link d3d11.lib d3dcompiler.lib d2d1.lib dwrite.lib ole32.lib avrt.lib user32.lib shell32.lib gdi32.lib propsys.lib winmm.lib psapi.lib
   ```

4. **Build with CMake:**
   
   ```bash
   # Configure the build; without tests GoogleTest is not needed
   cmake -B build -S . -DBUILD_TESTING=OFF

   # Build the project
   cmake --build build --config Release
   ```

5. **Build and Run Tests:**

   Using CMake with vcpkg:
   ```bash
   # Install GoogleTest via vcpkg
   vcpkg install gtest

   # Configure with vcpkg toolchain
   cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=<path_to_vcpkg>/scripts/buildsystems/vcpkg.cmake

   # Build
   cmake --build build --config Release

   # Run tests
   cd build
   ctest -C Release -V
   ```

## How to Run

- Run the compiled executable from a command prompt with any arguments you want:
  ```bat
  cloud-streaming-args-debugger.exe arg1 arg2 "another argument"
  ```

- Commands in the application:
  - Type `exit` or press Escape to quit
  - Type `save` to save timestamp and FPS data
  - Type `read` to load previously saved data
  - The audio level meter on the right shows microphone input

## Releasing

Push a tag to publish a release, for example `git tag v1.0.0 && git push origin v1.0.0`. CI builds and tests the tagged commit, then attaches the zip and its SHA-256 checksum. A tag with a hyphen, such as `v1.1.0-rc1`, becomes a pre-release.

## License

[MIT](LICENSE). The executable includes the [QR Code generator library](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki, also under the MIT License; see [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
