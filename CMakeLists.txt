cmake_minimum_required(VERSION 3.20)
project(morris LANGUAGES C CXX)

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

option(MORRIS_PACK "build the packed table format (downloads zstd)" ON)
if(MORRIS_PACK)
  include(FetchContent)
  set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
  FetchContent_Declare(zstd
    URL https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
    SOURCE_SUBDIR build/cmake
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(zstd)

  add_library(morris_pack STATIC pack/packed.cpp)
  target_include_directories(morris_pack PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/pack/include
                                         PRIVATE ${zstd_SOURCE_DIR}/lib)
  target_link_libraries(morris_pack PUBLIC morris_core Threads::Threads PRIVATE libzstd_static)

  add_executable(pack tools/pack.cpp)
  target_link_libraries(pack PRIVATE morris_pack)

  add_executable(probe tools/probe.cpp)
  target_link_libraries(probe PRIVATE morris_pack)

  add_executable(engine tools/engine.cpp)
  target_link_libraries(engine PRIVATE morris_pack)

  add_executable(tablestats tools/tablestats.cpp)
  target_link_libraries(tablestats PRIVATE morris_pack)
endif()

add_executable(stats tools/stats.cpp)
target_link_libraries(stats PRIVATE morris_core)

add_executable(analyze tools/analyze.cpp)
target_link_libraries(analyze PRIVATE morris_core)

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
