cmake_minimum_required(VERSION 3.16)
project(WaveformRealizzer VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Windows: link the C runtime statically. The SDK's prebuilt glew32s.lib uses the
# static runtime (mixing runtimes triggers LNK4098), and a static runtime means
# the plugin does not depend on the VC++ redistributable being installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(APPLE)
    # Resolume on macOS runs natively on both Apple Silicon and Intel.
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "" FORCE)
    endif()
endif()

option(WFR_BUILD_TESTS "Build unit tests and the offscreen render harness" ON)

set(FFGL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/ffgl)
set(MINIAUDIO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/miniaudio)
if(NOT EXISTS ${FFGL_DIR}/source/lib/FFGLSDK.cpp)
    message(FATAL_ERROR "FFGL SDK missing: run `git submodule update --init --recursive`")
endif()

# ---------------------------------------------------------------------------
# FFGL SDK (compiled as one translation unit, as the SDK intends)
# ---------------------------------------------------------------------------
add_library(ffgl_sdk STATIC ${FFGL_DIR}/source/lib/FFGLSDK.cpp)
target_include_directories(ffgl_sdk PUBLIC ${FFGL_DIR}/source/lib)
if(WIN32)
    target_include_directories(ffgl_sdk PUBLIC ${FFGL_DIR}/deps/glew-2.1.0/include)
    target_compile_definitions(ffgl_sdk PUBLIC GLEW_STATIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(ffgl_sdk PUBLIC ${FFGL_DIR}/deps/glew-2.1.0/lib/Release/x64/glew32s.lib opengl32)
elseif(APPLE)
    target_compile_definitions(ffgl_sdk PUBLIC TARGET_OS_MAC=1 GL_SILENCE_DEPRECATION)
    target_link_libraries(ffgl_sdk PUBLIC "-framework OpenGL" "-framework Carbon" "-framework AppKit")
else()
    find_package(OpenGL REQUIRED)
    find_package(GLEW REQUIRED)
    target_link_libraries(ffgl_sdk PUBLIC GLEW::GLEW OpenGL::GL)
endif()

# ---------------------------------------------------------------------------
# Core: audio analysis + curve models (no GL, unit tested)
# ---------------------------------------------------------------------------
add_library(wfr_core STATIC
    src/AudioAnalyzer.cpp
    src/Curves.cpp
)
target_include_directories(wfr_core PUBLIC src)

# ---------------------------------------------------------------------------
# Audio capture via miniaudio
# ---------------------------------------------------------------------------
add_library(wfr_capture STATIC src/AudioCapture.cpp)
target_include_directories(wfr_capture PUBLIC src PRIVATE ${MINIAUDIO_DIR})
if(WIN32)
    target_compile_definitions(wfr_capture PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
elseif(APPLE)
    target_link_libraries(wfr_capture PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(wfr_capture PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

# ---------------------------------------------------------------------------
# The FFGL plugin
# ---------------------------------------------------------------------------
add_library(WaveformRealizzer MODULE src/WaveformRealizzer.cpp)
target_link_libraries(WaveformRealizzer PRIVATE ffgl_sdk wfr_core wfr_capture)

if(WIN32)
    target_sources(WaveformRealizzer PRIVATE ${FFGL_DIR}/build/windows/FFGLPlugins.def)
    set_target_properties(WaveformRealizzer PROPERTIES PREFIX "" SUFFIX ".dll")
elseif(APPLE)
    set_target_properties(WaveformRealizzer PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION bundle
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
        MACOSX_BUNDLE_GUI_IDENTIFIER com.waveformrealizzer.ffgl
        MACOSX_BUNDLE_BUNDLE_NAME WaveformRealizzer
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    )
else()
    set_target_properties(WaveformRealizzer PROPERTIES PREFIX "")
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(WFR_BUILD_TESTS)
    enable_testing()
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE wfr_core)
    add_test(NAME core COMMAND test_core)

    # Offscreen host emulator: loads the built plugin through plugMain like a
    # host does and renders frames to PNG (Linux, EGL + Mesa).
    if(UNIX AND NOT APPLE)
        find_library(EGL_LIB EGL)
        if(EGL_LIB)
            add_executable(render_harness tests/render_harness.cpp)
            target_include_directories(render_harness PRIVATE ${FFGL_DIR}/source/lib)
            target_link_libraries(render_harness PRIVATE ${EGL_LIB} OpenGL::GL GLEW::GLEW ${CMAKE_DL_LIBS})
            add_dependencies(render_harness WaveformRealizzer)
            add_test(NAME render COMMAND render_harness $<TARGET_FILE:WaveformRealizzer> ${CMAKE_CURRENT_BINARY_DIR}/renders)
        endif()
    endif()
endif()
