cmake_minimum_required(VERSION 3.21)
project(sim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenMP)
find_package(Chrono COMPONENTS Vehicle VSG CONFIG REQUIRED)

# Build SDL with the same MSVC runtime as Chrono. SDL's own CMakeLists predates
# CMP0091, so force it on or SDL ignores CMAKE_MSVC_RUNTIME_LIBRARY.
if(MSVC)
    set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${CHRONO_MSVC_RUNTIME_LIBRARY}")
endif()

# SDL2 (T150 wheel input + force feedback), downloaded and built as a static library
include(FetchContent)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_TEST   OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL  ON CACHE BOOL "" FORCE)
FetchContent_Declare(SDL2
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        release-2.32.8
        GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(SDL2)

add_executable(sim
        src/main.cpp
        src/core/scene.cpp
        src/core/vehicle.cpp
        src/peripherals/wheel.cpp
)
target_include_directories(sim PRIVATE src)
target_link_libraries(sim PRIVATE SDL2::SDL2-static)
target_link_libraries(sim PRIVATE ${CHRONO_TARGETS})
if(OpenMP_CXX_FOUND)
    target_link_libraries(sim PRIVATE OpenMP::OpenMP_CXX)
endif()

if(APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi)
    target_link_libraries(sim PRIVATE PkgConfig::HIDAPI)
    target_compile_definitions(sim PRIVATE WHEEL_HID=1)
endif()

target_compile_definitions(sim PRIVATE
        SIM_CHRONO_DATA_DIR="${CHRONO_DATA_DIR}"
        SIM_VEHICLE_DATA_DIR="${CHRONO_VEHICLE_DATA_DIR}"
        SIM_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/assets/"
)

# Windows slop
if(MSVC)
    set_property(TARGET sim PROPERTY MSVC_RUNTIME_LIBRARY "${CHRONO_MSVC_RUNTIME_LIBRARY}")
endif()
add_CHRONO_DLLS_copy_command()

if(WIN32)
    file(GLOB SIM_RUNTIME_DLLS
            "C:/Users/jordi/chrono-install/bin/*.dll"
            "${CMAKE_CURRENT_SOURCE_DIR}/vsg-build/bin/*.dll")
    if(SIM_RUNTIME_DLLS)
        add_custom_command(TARGET sim POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SIM_RUNTIME_DLLS} $<TARGET_FILE_DIR:sim>
                COMMAND_EXPAND_LISTS)
    endif()
endif()
