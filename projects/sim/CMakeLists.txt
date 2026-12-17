cmake_minimum_required(VERSION 3.21)
project(sim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenMP)
find_package(SDL2 CONFIG REQUIRED)


find_package(Chrono COMPONENTS Vehicle VSG CONFIG REQUIRED)

add_executable(sim
        src/main.cpp
        src/core/scene.cpp
        src/core/vehicle.cpp
)
target_include_directories(sim PRIVATE src)
target_link_libraries(sim PRIVATE SDL2::SDL2)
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