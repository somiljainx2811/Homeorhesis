# Homeorhesis - native C++17: GLFW (window/input) + wgpu-native (WebGPU -> Vulkan/D3D12)
# + a small immediate-mode UI. Shares its GPU/window/UI layer with the Notes project.
#
#   cmake -B build -DCMAKE_BUILD_TYPE=Release -DPROJECT_DEPS_DIR=/path/to/Project_Dependency
#   cmake --build build
#
# Or run scripts/fedora-setup.sh, which does all of that (including fetching the dependencies).
#
# wgpu-native: both the v25 layout (WGPUInstanceDescriptor::features) and the v26+ layout are supported -
# the GPU layer detects which one the headers in PROJECT_DEPS_DIR provide. Any release from v25.0.2.2 on works.

cmake_minimum_required(VERSION 3.20)
project(homeorhesis C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- GLFW ---------------------------------------------------------------------------------
include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
# Linux: build both X11 and Wayland backends when the Wayland tooling is installed; GLFW picks at run time.
if(UNIX AND NOT APPLE)
    find_program(HOMEORHESIS_WAYLAND_SCANNER wayland-scanner)
    if(HOMEORHESIS_WAYLAND_SCANNER)
        set(_homeorhesis_wayland_default ON)
    else()
        set(_homeorhesis_wayland_default OFF)
    endif()
    option(HOMEORHESIS_WAYLAND "Build GLFW's native Wayland backend (in addition to X11)" ${_homeorhesis_wayland_default})
    set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND ${HOMEORHESIS_WAYLAND} CACHE BOOL "" FORCE)
    message(STATUS "GLFW backends: X11=ON Wayland=${HOMEORHESIS_WAYLAND}")
endif()
FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(glfw)

# --- Shared dependency directory (wgpu-native, stb) ----------------------------------------------
set(PROJECT_DEPS_DIR "${CMAKE_SOURCE_DIR}/../../Project_Dependency" CACHE PATH
    "Directory containing wgpu-native and stb")
get_filename_component(PROJECT_DEPS_DIR "${PROJECT_DEPS_DIR}" ABSOLUTE)
if(NOT EXISTS "${PROJECT_DEPS_DIR}")
    message(FATAL_ERROR "PROJECT_DEPS_DIR does not exist: ${PROJECT_DEPS_DIR}\n"
        "Run scripts/fedora-setup.sh, or set it: cmake -B build -DPROJECT_DEPS_DIR=/path/to/Project_Dependency")
endif()

# The wgpu-native folder is picked per platform (it used to be hard-wired to the Windows build, which made
# every Linux build look for a Windows library).
if(WIN32)
    set(_wgpu_default_name "wgpu-windows-x86_64-msvc-release")
elseif(UNIX AND NOT APPLE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(_wgpu_default_name "wgpu-linux-aarch64-release")
    else()
        set(_wgpu_default_name "wgpu-linux-x86_64-release")
    endif()
else()
    set(_wgpu_default_name "wgpu-native")
endif()
set(WGPU_NATIVE_DIR "${PROJECT_DEPS_DIR}/${_wgpu_default_name}" CACHE PATH "Extracted wgpu-native release")
set(WGPU_NATIVE_INCLUDE_DIR "${WGPU_NATIVE_DIR}/include/webgpu" CACHE PATH "Directory with webgpu.h / wgpu.h")
set(WGPU_NATIVE_LIB_DIR "${WGPU_NATIVE_DIR}/lib" CACHE PATH "Directory with the wgpu-native binary")
if(NOT EXISTS "${WGPU_NATIVE_INCLUDE_DIR}/wgpu.h")
    message(FATAL_ERROR "wgpu.h not found at ${WGPU_NATIVE_INCLUDE_DIR}/wgpu.h (expected ${WGPU_NATIVE_DIR})")
endif()

# stb: use the copy in the shared dependency folder if it is complete, otherwise the one bundled in third_party/.
set(_stb_default "${CMAKE_SOURCE_DIR}/third_party/stb")
if(EXISTS "${PROJECT_DEPS_DIR}/stb/stb_truetype.h" AND EXISTS "${PROJECT_DEPS_DIR}/stb/stb_image.h" AND EXISTS "${PROJECT_DEPS_DIR}/stb/stb_image_write.h")
    set(_stb_default "${PROJECT_DEPS_DIR}/stb")
endif()
set(STB_DIR "${_stb_default}" CACHE PATH "Directory with stb_truetype.h, stb_image.h and stb_image_write.h")
foreach(_h stb_truetype.h stb_image.h stb_image_write.h)
    if(NOT EXISTS "${STB_DIR}/${_h}")
        message(FATAL_ERROR "${_h} not found in ${STB_DIR}")
    endif()
endforeach()

find_package(Threads REQUIRED)

add_executable(homeorhesis
    src/main.cpp
    src/window/window.cpp
    src/gpu/gpu_context.cpp
    src/ui/ui_renderer.cpp
    src/process/supervisor.cpp
    src/app/app.cpp
    src/app/canvas.cpp
    src/app/panes_chrome.cpp
    src/app/panes_side.cpp
    src/app/panes_dock.cpp
    src/app/overlays.cpp
    src/app/behavior.cpp
    src/app/dock_tabs.cpp
    src/app/export.cpp
    src/app/home.cpp
    src/app/project_io.cpp
)

target_include_directories(homeorhesis PRIVATE src "${WGPU_NATIVE_INCLUDE_DIR}" "${STB_DIR}")
target_compile_definitions(homeorhesis PRIVATE GLFW_INCLUDE_NONE)
if(UNIX AND NOT APPLE AND HOMEORHESIS_WAYLAND)
    target_compile_definitions(homeorhesis PRIVATE HOMEORHESIS_HAS_WAYLAND)
endif()
target_link_directories(homeorhesis PRIVATE ${WGPU_NATIVE_LIB_DIR})
target_link_libraries(homeorhesis PRIVATE glfw Threads::Threads)
if(MSVC)
    target_compile_options(homeorhesis PRIVATE /W3 /utf-8)
else()
    target_compile_options(homeorhesis PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# --- Fonts: copied next to the binary (resolved relative to the executable) -----------------------
# Inter + JetBrains Mono ship in src/assets/fonts. CJK fallback fonts are optional: drop NotoSansJP-Regular /
# NotoSansSC-Regular (.otf or .ttf) into $PROJECT_DEPS_DIR/fonts to use them, otherwise a system font is used.
set(HOMEORHESIS_FONT_DIR "${PROJECT_DEPS_DIR}/fonts" CACHE PATH "Optional directory with extra UI fonts")
foreach(_font Inter-Regular Inter-SemiBold JetBrainsMono-Regular NotoSansJP-Regular NotoSansSC-Regular)
    set(_found "")
    foreach(_ext otf ttf)
        if(EXISTS "${CMAKE_SOURCE_DIR}/src/assets/fonts/${_font}.${_ext}")
            set(_found "${CMAKE_SOURCE_DIR}/src/assets/fonts/${_font}.${_ext}")
            break()
        elseif(EXISTS "${HOMEORHESIS_FONT_DIR}/${_font}.${_ext}")
            set(_found "${HOMEORHESIS_FONT_DIR}/${_font}.${_ext}")
            break()
        endif()
    endforeach()
    if(_found)
        get_filename_component(_found_name "${_found}" NAME)
        add_custom_command(TARGET homeorhesis POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:homeorhesis>/src/assets/fonts"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_found}" "$<TARGET_FILE_DIR:homeorhesis>/src/assets/fonts/${_found_name}")
    endif()
endforeach()

if(WIN32)
    target_link_libraries(homeorhesis PRIVATE "${WGPU_NATIVE_LIB_DIR}/wgpu_native.dll.lib" userenv ws2_32 bcrypt advapi32 ntdll)
    add_custom_command(TARGET homeorhesis POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WGPU_NATIVE_LIB_DIR}/wgpu_native.dll" "$<TARGET_FILE_DIR:homeorhesis>")
elseif(UNIX AND NOT APPLE)
    if(EXISTS "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.a")
        target_link_libraries(homeorhesis PRIVATE "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.a")
    elseif(EXISTS "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.so")
        target_link_libraries(homeorhesis PRIVATE "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.so")
        set_target_properties(homeorhesis PROPERTIES BUILD_RPATH "${WGPU_NATIVE_LIB_DIR}" INSTALL_RPATH "$ORIGIN")
        add_custom_command(TARGET homeorhesis POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.so" "$<TARGET_FILE_DIR:homeorhesis>")
    else()
        message(FATAL_ERROR "Neither libwgpu_native.a nor libwgpu_native.so found in ${WGPU_NATIVE_LIB_DIR}")
    endif()
    target_link_libraries(homeorhesis PRIVATE m dl)
endif()

# --- Example worker for Code-Based nodes --------------------------------------------------------------
add_custom_command(TARGET homeorhesis POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/examples/hello_worker.py"
            "$<TARGET_FILE_DIR:homeorhesis>/examples/hello_worker.py")
