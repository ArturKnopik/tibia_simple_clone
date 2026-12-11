# Component libraries.
#
# Every component lives in its own folder with the same layout:
#   <Component>/CMakeLists.txt
#   <Component>/include/...   public headers (added to the include path of everything that links the component)
#   <Component>/src/...       implementation (private)
#
#   game2d_library(<target>
#     SOURCES <src/file.cpp>...       implementation files, relative to the component folder
#     [PUBLIC <target>...]            dependencies visible in the public headers
#     [PRIVATE <target>...])          dependencies used only by the implementation
#
# Creates a static library <target>.
function(game2d_library target)
  cmake_parse_arguments(ARG "" "" "SOURCES;PUBLIC;PRIVATE" ${ARGN})
  if(NOT ARG_SOURCES)
    message(FATAL_ERROR "game2d_library(${target}): SOURCES is required")
  endif()

  add_library(${target} STATIC ${ARG_SOURCES})
  target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(${target} PUBLIC ${ARG_PUBLIC} PRIVATE ${ARG_PRIVATE})
endfunction()
