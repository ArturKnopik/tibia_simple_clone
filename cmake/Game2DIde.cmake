# IDE integration (Visual Studio, CLion, VS Code):
#   game2d_ide_files(<target> FOLDER <solution folder> [PATHS <dir or file>...])
# - adds the headers found in PATHS (directories are searched recursively for *.h/*.hpp, relative to the
#   target's source directory) to the target, so they show up in the project;
# - mirrors the folder layout on disk as filters (source_group TREE);
# - puts the target into a solution folder.
# Headers are not compiled; adding them only affects the IDE view. New header files are picked up on the
# next CMake configure (CONFIGURE_DEPENDS makes the build re-run it automatically).
function(game2d_ide_files target)
  cmake_parse_arguments(ARG "" "FOLDER" "PATHS" ${ARGN})
  get_target_property(dir ${target} SOURCE_DIR)

  set(headers)
  foreach(path IN LISTS ARG_PATHS)
    set(full "${dir}/${path}")
    if(IS_DIRECTORY "${full}")
      file(GLOB_RECURSE found CONFIGURE_DEPENDS "${full}/*.h" "${full}/*.hpp")
      list(APPEND headers ${found})
    else()
      list(APPEND headers "${full}")
    endif()
  endforeach()
  if(headers)
    target_sources(${target} PRIVATE ${headers})
  endif()

  get_target_property(sources ${target} SOURCES)
  set(files)
  foreach(source IN LISTS sources)
    cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${dir}" NORMALIZE OUTPUT_VARIABLE abs)
    cmake_path(IS_PREFIX dir "${abs}" NORMALIZE inside)
    if(inside)
      list(APPEND files "${abs}")
    endif()
  endforeach()
  source_group(TREE "${dir}" FILES ${files})

  if(ARG_FOLDER)
    set_target_properties(${target} PROPERTIES FOLDER "${ARG_FOLDER}")
  endif()
endfunction()

# Executables started from the IDE run in the project root (Data/, Maps/, Assets/ are found there).
function(game2d_ide_app target)
  set_target_properties(${target} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endfunction()
