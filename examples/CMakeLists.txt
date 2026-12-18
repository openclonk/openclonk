# Distributed under the ISC license. See COPYING.
cmake_minimum_required(VERSION 3.16...3.31)
project(simulation-example LANGUAGES CXX C)

set(OPENCLONK_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "OpenClonk checkout")
set(HEADLESS_ONLY ON CACHE BOOL "Build the headless engine")
add_subdirectory("${OPENCLONK_SOURCE_DIR}" engine EXCLUDE_FROM_ALL)

add_executable(simulation-example simulation.cpp)
target_compile_features(simulation-example PRIVATE cxx_std_17)
target_link_libraries(simulation-example PRIVATE OpenClonk::Simulation)
