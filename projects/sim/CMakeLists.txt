cmake_minimum_required(VERSION 3.18)
project(sim)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Chrono COMPONENTS Vehicle Irrlicht CONFIG REQUIRED)

add_executable(sim main.cpp)

# Don't worry abt this, this is a weird macos permission thing
if(APPLE)
    set_target_properties(sim PROPERTIES MACOSX_BUNDLE TRUE)
endif()

target_compile_definitions(sim PRIVATE
        "CHRONO_DATA_DIR=\"${CHRONO_DATA_DIR}\"")
target_link_libraries(sim PRIVATE ${CHRONO_TARGETS})