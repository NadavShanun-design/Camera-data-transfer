cmake_minimum_required(VERSION 3.10)
project(ToFSimulator)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(tof_core
    src/mock_star_api.cpp
    src/tof_data_generator.cpp
    src/color_map.cpp
    src/ply_loader.cpp
    src/spacewire_link.cpp
)
target_include_directories(tof_core PUBLIC src)

add_executable(ToFSimulator src/main.cpp)
target_link_libraries(ToFSimulator PRIVATE tof_core)

enable_testing()
add_executable(test_spacewire_link tests/test_spacewire_link.cpp)
target_link_libraries(test_spacewire_link PRIVATE tof_core)
# Plain asserts must stay active even when CMAKE_BUILD_TYPE=Release defines NDEBUG.
if(MSVC)
    target_compile_options(test_spacewire_link PRIVATE /UNDEBUG)
else()
    target_compile_options(test_spacewire_link PRIVATE -UNDEBUG)
endif()
add_test(NAME spacewire_link COMMAND test_spacewire_link)
