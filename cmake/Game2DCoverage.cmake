# Code coverage instrumentation (GAME2D_COVERAGE=ON). Used by tools/coverage.ps1 and tools/coverage.sh;
# use a separate build directory (build-coverage) and the Debug configuration.
# - MSVC / clang-cl: full PDBs without incremental linking, which OpenCppCoverage reads (no code changes needed);
# - GCC / Clang: gcov instrumentation (--coverage), read by gcovr (Clang through `llvm-cov gcov`).
# Applies to every target defined after this file is included (shared, Server, Client, MapEditor, Gui, Tests).
if(NOT GAME2D_COVERAGE)
  return()
endif()

get_property(_game2d_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _game2d_multi_config AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
  message(WARNING "GAME2D_COVERAGE: use CMAKE_BUILD_TYPE=Debug; optimised code gives misleading line coverage")
endif()

if(MSVC)
  message(STATUS "GAME2D_COVERAGE: MSVC debug info for OpenCppCoverage (build the Debug configuration)")
  add_compile_options($<$<CONFIG:Debug>:/Zi>)
  add_link_options($<$<CONFIG:Debug>:/DEBUG:FULL> $<$<CONFIG:Debug>:/INCREMENTAL:NO>)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  message(STATUS "GAME2D_COVERAGE: gcov instrumentation (--coverage) for ${CMAKE_CXX_COMPILER_ID}")
  add_compile_options(--coverage -O0 -g -fno-inline)
  add_link_options(--coverage)
else()
  message(FATAL_ERROR "GAME2D_COVERAGE: unsupported compiler ${CMAKE_CXX_COMPILER_ID}")
endif()
