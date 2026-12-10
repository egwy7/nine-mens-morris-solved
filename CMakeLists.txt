cmake_minimum_required(VERSION 3.20)
project(morris LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/permissive->
                      $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
else()
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall> $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
                      $<$<COMPILE_LANGUAGE:CXX>:-Wpedantic>)
endif()

add_library(morris_core INTERFACE)
target_include_directories(morris_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/core/include)

find_package(Threads REQUIRED)

add_library(morris_solver STATIC solver/tablebase.cpp)
target_include_directories(morris_solver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/solver/include)
target_link_libraries(morris_solver PUBLIC morris_core Threads::Threads)

add_executable(stats tools/stats.cpp)
target_link_libraries(stats PRIVATE morris_core)

add_executable(solve tools/solve.cpp)
target_link_libraries(solve PRIVATE morris_solver)

include(CheckLanguage)
check_language(CUDA)
if(CMAKE_CUDA_COMPILER)
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES native)
  endif()
  enable_language(CUDA)
  set(CMAKE_CUDA_STANDARD 20)
  set(CMAKE_CUDA_STANDARD_REQUIRED ON)

  add_executable(gpusolve cuda/gpusolve.cu)
  target_link_libraries(gpusolve PRIVATE morris_core)
  target_compile_options(gpusolve PRIVATE $<$<COMPILE_LANGUAGE:CUDA>:--expt-relaxed-constexpr>
                                          $<$<COMPILE_LANGUAGE:CUDA>:-lineinfo>)
else()
  message(STATUS "no CUDA compiler, skipping gpusolve")
endif()

enable_testing()
add_subdirectory(tests)
