cmake_minimum_required(VERSION 3.14 FATAL_ERROR)

# some dependencies still ask for CMake < 3.5, which is now a hard error
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# pin every target to the same MSVC runtime, mixing /MT and /MD fails to link
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

project(slope LANGUAGES C CXX)   # C for the tree-sitter grammars

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SLOPE_PYTHON "Build the slope Python module" OFF)
if (SLOPE_PYTHON)
  # every static library ends up inside a shared Python module
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

include(CPM)
include(eigen)
# which Eigen slope compiles against; every file including slope must see the same one
get_target_property(_slope_eigen_dirs Eigen3::Eigen INTERFACE_INCLUDE_DIRECTORIES)
string(REGEX REPLACE "\\$<[A-Z_]+_INTERFACE:([^>]*)>" "\\1" _slope_eigen_dirs "${_slope_eigen_dirs}")
foreach(_dir ${_slope_eigen_dirs})
    if(EXISTS "${_dir}/Eigen/src/Core/util/Macros.h")
        file(STRINGS "${_dir}/Eigen/src/Core/util/Macros.h" _v REGEX "#define EIGEN_(WORLD|MAJOR|MINOR)_VERSION")
        string(REGEX REPLACE ".*WORLD_VERSION ([0-9]+).*MAJOR_VERSION ([0-9]+).*MINOR_VERSION ([0-9]+).*" "\\1.\\2.\\3" _v "${_v}")
        message(STATUS "slope: Eigen ${_v} from ${_dir}")
        break()
    endif()
endforeach()
if (EMSCRIPTEN)
  include(web)
else()
  include(polyscope)
endif()
include(spdlog)
include(fmt)
include(yamlcpp)
if (NOT EMSCRIPTEN)
  include(luajit)
endif()
include(treesitter)

## External tools configuration
if (NOT EMSCRIPTEN) # none of them runs in a browser
find_package(OpenGL REQUIRED)
# tried first, because ExternalTools.cpp looks for these programs again at run time
find_package(LATEX COMPONENTS PDFLATEX)
# System32 ships an unrelated convert.exe
if (WIN32)
  # purge a cached System32 convert.exe
  file(TO_CMAKE_PATH "$ENV{SystemRoot}/" _slope_sysroot)
  string(TOLOWER "${_slope_sysroot}" _slope_sysroot)
  string(TOLOWER "${SLOPE_CONVERT}" _slope_convert)
  string(FIND "${_slope_convert}" "${_slope_sysroot}" _slope_pos)
  if (_slope_pos EQUAL 0)
    unset(SLOPE_CONVERT CACHE)
  endif()
  find_program(SLOPE_CONVERT NAMES magick)
else()
  find_program(SLOPE_CONVERT NAMES convert magick)
endif()
if (NOT SLOPE_CONVERT)
  message(WARNING "Could not find the 'magick'/'convert' tool (imagemagick), LaTeX and --export will fail unless it is installed later")
endif()
# imagemagick needs it to read pdf
find_program(SLOPE_GHOSTSCRIPT NAMES gswin64c gswin32c gs)
if (NOT SLOPE_GHOSTSCRIPT)
  message(WARNING "Could not find ghostscript (gs/gswin64c), imagemagick cannot read pdf and LaTeX will fail unless it is installed later")
endif()
if (PDFLATEX_COMPILER)
  set(SLOPE_PDFLATEX ${PDFLATEX_COMPILER})
else()
  message(WARNING "Could not find pdflatex, formulas will fail unless it is installed later")
endif()
endif()

## Video playback is opt-in content, a missing ffmpeg is not a build error but
## a Video primitive that will refuse to play at runtime.
find_program(SLOPE_FFMPEG ffmpeg)
find_program(SLOPE_FFPROBE ffprobe)
if (NOT SLOPE_FFMPEG OR NOT SLOPE_FFPROBE)
  message(STATUS "ffmpeg/ffprobe not found, the Video primitive will be unavailable")
  set(SLOPE_FFMPEG ffmpeg)
  set(SLOPE_FFPROBE ffprobe)
endif()

## Where "#include <...>" inside a shader looks for the shader stdlib. Defaults
## to the source tree, which is what a build-from-source workflow wants; the
## install rule below also drops a copy under share/ for an installed slope.
set(SLOPE_SHADER_PATH "${PROJECT_SOURCE_DIR}/src/shaders/" CACHE PATH
    "Directory the shader stdlib (#include <...>) is read from")

if (EMSCRIPTEN) # where web/pack.mjs puts them
  set(SLOPE_SHADER_PATH "/slope/shaders/")
endif()

message(STATUS "pdflatex compiler: ${SLOPE_PDFLATEX}")
message(STATUS "convert tool: ${SLOPE_CONVERT}")
message(STATUS "ghostscript: ${SLOPE_GHOSTSCRIPT}")
message(STATUS "ffmpeg: ${SLOPE_FFMPEG}")
message(STATUS "shader stdlib: ${SLOPE_SHADER_PATH}")
# the highlight queries assembled by cmake/treesitter.cmake
set(SLOPE_QUERY_PATH "${SLOPE_QUERY_BUILD_DIR}/" CACHE PATH
    "where Code looks for the tree-sitter highlight queries")
if (EMSCRIPTEN)
  set(SLOPE_QUERY_PATH "/slope/queries/")
endif()
message(STATUS "highlight queries: ${SLOPE_QUERY_PATH}")
# per build dir, it holds the tool paths
configure_file(${PROJECT_SOURCE_DIR}/src/content/config/Options.cpp.in
               ${CMAKE_BINARY_DIR}/slope_generated/Options.cpp)
list(APPEND SLOPE_GENERATED_SOURCES ${CMAKE_BINARY_DIR}/slope_generated/Options.cpp)


file(GLOB SRC_lib
     "src/content/config/*"
     "src/content/authoring/*"
     "src/content/core/*"
     "src/content/screen_primitives/*"
     "src/content/screen_primitives/text/*"
     "src/content/screen_primitives/media/*"
     "src/content/screen_primitives/shapes/*"
     "src/content/screen_primitives/layout/*"
     "src/content/screen_primitives/gpu/*"
     "src/content/screen_primitives/plots/*"
     "src/content/screen_primitives/widgets/*"
     "src/content/polyscope_primitives/*"
     "src/content/polyscope_primitives/quantities/*"
     "src/math/*"
     "src/slides/core/*"
     "src/slides/deck/*"
     "src/slides/deck/items/*"
     "src/slides/ui/*"
     "src/slides/capture/*"
     "src/slides/output/*"
     "src/slides/prompter/*"
     "src/slope.h"
     "src/extern/*"
)
# stale copy left by older configures
list(REMOVE_ITEM SRC_lib ${PROJECT_SOURCE_DIR}/src/content/config/Options.cpp)
file(GLOB HEADER_LIST CONFIGURE_DEPENDS "src/*.h*")

## The library
add_library(slope STATIC ${SRC_lib} ${SLOPE_GENERATED_SOURCES})
target_link_libraries(slope PUBLIC polyscope Eigen3::Eigen spdlog OpenGL::GL fmt yaml-cpp luajit
                                  tree-sitter ${SLOPE_GRAMMAR_TARGETS})
# for screenshot.cpp, GLFW only loads X11 at run time
if (UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
  find_package(X11 REQUIRED)
  target_link_libraries(slope PRIVATE X11::X11)
endif()
target_compile_features(slope PUBLIC cxx_std_20)
# MSVC's <cmath> only defines M_PI etc. when this is set, unlike glibc/libc++
target_compile_definitions(slope PUBLIC $<$<PLATFORM_ID:Windows>:_USE_MATH_DEFINES>)
target_include_directories(slope PUBLIC src/ PRIVATE)
# the .ply reader polyscope ships with
target_include_directories(slope SYSTEM PRIVATE ${polyscope_SOURCE_DIR}/deps/happly)
set_target_properties(slope PROPERTIES PUBLIC_HEADER "${HEADER_LIST}")

##INSTALL
install(TARGETS slope
        EXPORT slope
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin
        INCLUDES DESTINATION include
        PUBLIC_HEADER DESTINATION include/slope
        )

install(DIRECTORY src/shaders/ DESTINATION share/slope/shaders
        FILES_MATCHING PATTERN "*.glsl")

install(DIRECTORY src/docs/ DESTINATION share/slope/docs
        FILES_MATCHING PATTERN "*.yaml")

install(DIRECTORY ${SLOPE_QUERY_BUILD_DIR}/ DESTINATION share/slope/queries
        FILES_MATCHING PATTERN "*.scm")

if (SLOPE_PYTHON)
  add_subdirectory(python)
endif()

option(BUILD_SLOPE_TESTS "Build the slope test suite" OFF)

if (BUILD_SLOPE_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

