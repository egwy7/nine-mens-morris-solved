cmake_minimum_required(VERSION 3.20)
project(morris LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(morris_core INTERFACE)
target_include_directories(morris_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/core/include)

add_executable(stats tools/stats.cpp)
target_link_libraries(stats PRIVATE morris_core)

enable_testing()
add_subdirectory(tests)
