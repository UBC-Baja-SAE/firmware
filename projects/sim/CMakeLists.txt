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
        src/core/paths.cpp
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

# ---------------------------------------------------------------------------
# Portable package: a zip that runs on another Windows PC with nothing installed
# (needs only a GPU driver with Vulkan, which every current driver has).
#   cmake --build build --config Release
#   cd build && cpack -C Release            -> build/sim-<version>-win64.zip
# To try the layout without zipping:
#   cmake --install build --config Release --prefix dist
# ---------------------------------------------------------------------------
if(WIN32)
    install(TARGETS sim RUNTIME DESTINATION .)

    # Only the DLLs sim.exe really loads, found by walking its import tables
    # (not every DLL in chrono-install/bin and vsg-build/bin).
    set(SIM_DLL_DIRS
            "$<TARGET_FILE_DIR:sim>"
            "C:/Users/jordi/chrono-install/bin"
            "${CMAKE_CURRENT_SOURCE_DIR}/vsg-build/bin")
    install(CODE "set(SIM_EXE \"$<TARGET_FILE:sim>\")\nset(SIM_DLL_DIRS \"${SIM_DLL_DIRS}\")")
    install(CODE [[
        file(GET_RUNTIME_DEPENDENCIES
                EXECUTABLES "${SIM_EXE}"
                DIRECTORIES ${SIM_DLL_DIRS}
                RESOLVED_DEPENDENCIES_VAR sim_deps
                UNRESOLVED_DEPENDENCIES_VAR sim_missing
                CONFLICTING_DEPENDENCIES_PREFIX sim_conflict
                # API sets and the Vulkan loader come with Windows / the GPU driver
                PRE_EXCLUDE_REGEXES "^[Aa][Pp][Ii]-[Mm][Ss]-" "^[Ee][Xx][Tt]-[Mm][Ss]-"
                                    "^[Vv][Uu][Ll][Kk][Aa][Nn]-1\\.[Dd][Ll][Ll]$"
                # Anything under C:\Windows is part of the OS
                POST_EXCLUDE_REGEXES ".*[/\\][Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\].*")
        foreach(name IN LISTS sim_conflict_FILENAMES)
            list(GET sim_conflict_${name} 0 first)  # same DLL in several dirs: take the first
            list(APPEND sim_deps "${first}")
        endforeach()
        if(sim_missing)
            message(WARNING "sim: could not find these DLLs, the package may not start: ${sim_missing}")
        endif()
        file(INSTALL ${sim_deps} DESTINATION "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}")
    ]])

    # MSVC C++ runtime (+ OpenMP), so the other PC needs no VC++ redistributable
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    if(OpenMP_CXX_FOUND)
        set(CMAKE_INSTALL_OPENMP_LIBRARIES ON)
    endif()
    include(InstallRequiredSystemLibraries)

    # Chrono data: just the files the VSG visualizer opens, not the whole data folder
    set(SIM_CHRONO_DATA_FILES
            logo_chrono_alpha.png
            textures/greenwhite.png
            vsg/textures/vsg_skydome.jpg
            vsg/textures/COM_symbol.png
            vsg/fonts/OpenSans-Bold.vsgb
            vsg/fonts/Ubuntu_Mono/UbuntuMono-Regular.ttf)
    foreach(f IN LISTS SIM_CHRONO_DATA_FILES)
        get_filename_component(d "${f}" DIRECTORY)
        install(FILES "${CHRONO_DATA_DIR}/${f}" DESTINATION "data/chrono/${d}")
    endforeach()
    install(DIRECTORY "${CHRONO_DATA_DIR}/vsg/shaders" DESTINATION data/chrono/vsg)  # compiled at startup

    # Our assets: the car, and the track OBJ + MTL + only the textures the MTL uses
    set(SIM_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/src/assets")
    install(DIRECTORY "${SIM_ASSETS}/roxy" DESTINATION data/assets)
    file(STRINGS "${SIM_ASSETS}/dsdeserthills/track.mtl" track_maps REGEX "^map_")
    set(track_files track.obj track.mtl)
    foreach(line IN LISTS track_maps)
        string(REGEX REPLACE "^map_[A-Za-z]+[ \t]+" "" tex "${line}")
        string(STRIP "${tex}" tex)
        list(APPEND track_files "${tex}")
    endforeach()
    list(REMOVE_DUPLICATES track_files)
    list(TRANSFORM track_files PREPEND "${SIM_ASSETS}/dsdeserthills/")
    install(FILES ${track_files} DESTINATION data/assets/dsdeserthills)

    set(CPACK_GENERATOR ZIP)
    set(CPACK_PACKAGE_NAME sim)
    set(CPACK_PACKAGE_VERSION 0.1.0)
    set(CPACK_PACKAGE_FILE_NAME "sim-${CPACK_PACKAGE_VERSION}-win64")
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
    include(CPack)
endif()
