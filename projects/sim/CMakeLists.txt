cmake_minimum_required(VERSION 3.21)
project(sim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Chrono COMPONENTS Vehicle VSG CONFIG REQUIRED)

add_executable(sim
        src/main.cpp
        src/core/scene.cpp
        src/core/vehicle.cpp
)
target_include_directories(sim PRIVATE src)

target_link_libraries(sim PRIVATE ${CHRONO_TARGETS})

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