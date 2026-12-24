cmake_minimum_required(VERSION 3.18)
project(CloudStreamingArgsDebugger LANGUAGES CXX)

# Use C++20 project-wide. The GitHub Actions build.yml invokes cl with
# /std:c++20 directly; keep the CMake path in sync so the two build modes
# compile the same language.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Specify that this is a Win32 application with wWinMain entry point
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /SUBSYSTEM:WINDOWS")

option(ENABLE_ASAN "Build with AddressSanitizer (MSVC)" OFF)
if(MSVC AND ENABLE_ASAN)
    # /RTC1, a CMake default for Debug, is not supported together with ASan.
    string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
    add_compile_options("/fsanitize=address")
    add_link_options("/INCREMENTAL:NO")
endif()

# Header paths
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Define build output directory
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/build)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_CURRENT_SOURCE_DIR}/build)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_CURRENT_SOURCE_DIR}/build)

# Build main executable
add_executable(cloud-streaming-args-debugger
    WIN32                        # Specify that the application uses WinMain instead of main
    cli_args_debugger.cpp
    audio_capture.cpp
    log_manager.cpp
    path_info.cpp
    saved_data.cpp
    seh_wrapper.cpp
    qrcodegen.cpp                # Include QR code generator
)

# Link required libraries
target_link_libraries(cloud-streaming-args-debugger PRIVATE
    d3d11
    d3dcompiler
    d2d1
    dwrite
    ole32
    avrt
    user32
    shell32
    gdi32
    propsys
    winmm
    psapi
)

# Windows-specific compiler options
if(MSVC)
    # Use /EHsc for main file (structured exception handling for C++, SEH exceptions aren't automatically caught)
    target_compile_options(cloud-streaming-args-debugger PRIVATE "/EHsc")
    
    # Explicitly specify UNICODE
    target_compile_definitions(cloud-streaming-args-debugger PRIVATE 
        "UNICODE" 
        "_UNICODE"
    )
    
    # Additional security checks
    target_compile_options(cloud-streaming-args-debugger PRIVATE "/sdl")

    # Link the C++ runtime statically: streaming machines often do not have the
    # Visual C++ Redistributable installed.
    set_property(TARGET cloud-streaming-args-debugger PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Installation (optional)
install(TARGETS cloud-streaming-args-debugger DESTINATION bin)

# Tests need GoogleTest; -DBUILD_TESTING=OFF builds the application alone.
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
