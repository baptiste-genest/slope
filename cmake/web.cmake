# Browser build, configured with "emcmake cmake". It swaps what has no browser
# version, the rest of slope builds as it is.
#
#   emcmake cmake -S . -B <dir> -DBUILD_SLOPE_EXAMPLES=ON -DSLOPE_NATIVE_BUILD=<native dir>
#   cmake --build <dir> --target tangent_plane_web
#
# A deck's latex is rendered by its native program, since no latex runs in a browser.
set(SLOPE_NATIVE_BUILD "" CACHE PATH "native build dir holding the same decks, for their latex images")

set(SLOPE_WEB_DIR ${PROJECT_SOURCE_DIR}/web CACHE INTERNAL "")

# on the top directory too, a project using slope is built with the same flags
set(_dirs ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
list(REMOVE_DUPLICATES _dirs)
foreach(_d ${_dirs})
  # fmt calls malloc without declaring it, which only libc++ minds
  set_property(DIRECTORY ${_d} APPEND PROPERTY COMPILE_OPTIONS -fwasm-exceptions -msimd128
               "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdlib>")
  set_property(DIRECTORY ${_d} APPEND PROPERTY INCLUDE_DIRECTORIES ${SLOPE_WEB_DIR}/include)
  set_property(DIRECTORY ${_d} APPEND PROPERTY LINK_OPTIONS -fwasm-exceptions)
endforeach()

add_library(glad INTERFACE)
target_include_directories(glad INTERFACE ${SLOPE_WEB_DIR}/include)
add_library(glfw INTERFACE)
target_compile_options(glfw INTERFACE -sUSE_GLFW=3)
target_link_options(glfw INTERFACE -sUSE_GLFW=3)

# polyscope, patched in the build tree so the shared cache stays pristine
CPMAddPackage(
  NAME polyscope
  VERSION 2.6.1
  GITHUB_REPOSITORY "nmwsharp/polyscope"
  DOWNLOAD_ONLY YES
)
set(_src ${CMAKE_BINARY_DIR}/polyscope_web)
file(SHA256 ${SLOPE_WEB_DIR}/polyscope.patch _hash)
set(_stamp "")
if (EXISTS ${_src}/.slope_patch)
  file(READ ${_src}/.slope_patch _stamp)
endif()
if (NOT _stamp STREQUAL _hash)
  file(REMOVE_RECURSE ${_src})
  file(COPY ${polyscope_SOURCE_DIR}/ DESTINATION ${_src} PATTERN ".git" EXCLUDE)
  execute_process(COMMAND patch -p1 -i ${SLOPE_WEB_DIR}/polyscope.patch
                  WORKING_DIRECTORY ${_src} RESULT_VARIABLE _rc)
  if (_rc)
    message(FATAL_ERROR "web/polyscope.patch does not apply")
  endif()
  file(WRITE ${_src}/.slope_patch ${_hash})
endif()
set(polyscope_SOURCE_DIR ${_src})
set(POLYSCOPE_BACKEND_OPENGL3_EGL OFF CACHE STRING "" FORCE)
set(POLYSCOPE_BACKEND_OPENGL_MOCK OFF CACHE BOOL "" FORCE)
set(_flags "${CMAKE_CXX_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -w")
add_subdirectory(${_src} ${CMAKE_BINARY_DIR}/polyscope_build EXCLUDE_FROM_ALL SYSTEM)
set(CMAKE_CXX_FLAGS "${_flags}")
target_compile_definitions(imgui PRIVATE IMGUI_IMPL_OPENGL_ES3)

# plain Lua has the same C API, a JIT cannot run in a browser
CPMAddPackage(
  NAME lua51
  URL https://www.lua.org/ftp/lua-5.1.5.tar.gz
  URL_HASH SHA1=b3882111ad02ecc6b972f8c1241647905cb2e3fc
  DOWNLOAD_ONLY YES
)
file(GLOB _lua ${lua51_SOURCE_DIR}/src/*.c)
list(FILTER _lua EXCLUDE REGEX "/(lua|luac|print)\\.c$")
add_library(luajit STATIC ${_lua})
target_compile_options(luajit PRIVATE -w)
target_include_directories(luajit SYSTEM PUBLIC ${lua51_SOURCE_DIR}/src ${lua51_SOURCE_DIR}/etc)

add_library(OpenGL::GL INTERFACE IMPORTED GLOBAL)

# one thread, so a project asking for OpenMP gets its pragmas ignored
set(OpenMP_CXX_FLAGS "-Wno-unknown-pragmas" CACHE INTERNAL "")
set(OpenMP_CXX_LIB_NAMES "" CACHE INTERNAL "")

# Makes <target>_web, a folder <target>_web/ holding index.html and what it loads.
# Files the deck reads outside its own folder are given after it.
function(slope_web_deck target project)
  get_filename_component(project ${project} ABSOLUTE)
  if (NOT SLOPE_NATIVE_BUILD)
    message(STATUS "web: set SLOPE_NATIVE_BUILD to get ${target}_web")
    return()
  endif()
  set(out ${CMAKE_BINARY_DIR}/${target}_web)
  set(cache ${CMAKE_BINARY_DIR}/web_assets/${target})
  file(MAKE_DIRECTORY ${out} ${cache})
  set(SLOPE_WEB_TITLE ${target})
  configure_file(${SLOPE_WEB_DIR}/shell.html ${CMAKE_BINARY_DIR}/web_assets/${target}.html @ONLY)

  add_custom_target(${target}_web_assets
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${cache}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${cache}
    COMMAND ${SLOPE_NATIVE_BUILD}/${target} --project_path ${project} --web_assets ${cache}
    WORKING_DIRECTORY ${project}
    COMMENT "Rendering the latex of ${target}"
    VERBATIM)
  add_dependencies(${target} ${target}_web_assets)
  set_target_properties(${target} PROPERTIES
    OUTPUT_NAME index SUFFIX .html RUNTIME_OUTPUT_DIRECTORY ${out}
    LINK_DEPENDS "${CMAKE_BINARY_DIR}/web_assets/${target}.html")
  target_link_options(${target} PRIVATE
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2
    -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=4MB -sFORCE_FILESYSTEM=1
    --shell-file ${CMAKE_BINARY_DIR}/web_assets/${target}.html
    "SHELL:--exclude-file *.mp4" # video: needs ffmpeg
    "SHELL:--preload-file ${project}@/deck"
    "SHELL:--preload-file ${cache}@/slope_cache"
    "SHELL:--preload-file ${SLOPE_WEB_DIR}/../src/shaders@/slope/shaders"
    "SHELL:--preload-file ${CMAKE_BINARY_DIR}/slope_queries@/slope/queries")
  foreach(f ${ARGN})
    get_filename_component(f ${f} ABSOLUTE)
    file(RELATIVE_PATH rel ${project} ${f})
    get_filename_component(at /deck/${rel} ABSOLUTE)
    target_link_options(${target} PRIVATE "SHELL:--preload-file ${f}@${at}")
  endforeach()
  add_custom_target(${target}_web DEPENDS ${target})
endfunction()
