# Unit Tests for DirectX Args Debugger

This directory contains comprehensive unit tests for the DirectX Args Debugger application.

## What is covered

Tests call the application's own code; do not add tests for copies of it, for
Windows API or for the standard library.

- **cli_args_tests.cpp** - formatting of the argument list shown on screen
- **qr_payload_tests.cpp** - contents of the QR code, size limit, JSON, shortened arguments
- **audio_peak_tests.cpp** - audio format detection and peak level
- **path_info_tests.cpp** - paths, OS and Wine/Proton detection
- **logging_tests.cpp** - log file
- **string_conversion_tests.cpp** - UTF-16 to UTF-8 conversion
- **data_persistence_tests.cpp** - the `save` and `read` commands
- **layout_tests.cpp** - position of every block on screens from 640x480 to 4K
- **pager_tests.cpp** - turning pages of long text
- **qr_image_tests.cpp** - QR code pixels, module size and quiet zone
- **fps_calculation_tests.cpp** - FPS, longest gap and frame pacing
- **seh_exception_tests.cpp** - exception handling around the audio thread (separate executable, `seh_wrapper_tests`)
- **smoke_test.ps1** - starts the built application and closes it in every supported way

## Running Tests Locally

### Using the provided batch file:
```batch
run_local_tests.bat
```

### Manual build and run:
```batch
cd build
cmake ..
cmake --build . --config Debug --target cli_args_tests seh_wrapper_tests
cd tests
cli_args_tests.exe
seh_wrapper_tests.exe
```

### Using CMake and vcpkg:
```bash
# Configure the build
cmake -B build -S .. -DCMAKE_TOOLCHAIN_FILE=<path_to_vcpkg>/scripts/buildsystems/vcpkg.cmake

# Build the tests
cmake --build build --config Release

# Run the tests
cd build
ctest -C Release -V
```

## Requirements

- Visual Studio 2022
- CMake 3.10 or higher
- vcpkg with gtest package installed
- Windows SDK

## Adding New Tests

To add new tests, follow the pattern in the existing tests:

1. Create a new TEST_F case with appropriate fixture
2. Define input data and expected outputs
3. Call the functions being tested
4. Use appropriate EXPECT_* macros to validate results

## CI Integration

Tests are automatically run as part of the GitHub Actions CI pipeline on every push and pull request.