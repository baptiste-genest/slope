# Browser build, configured by a deck's --export_web (web/export.cmake). It swaps
# what has no browser version, the rest of slope builds as it is.

set(SLOPE_WEB_DIR ${PROJECT_SOURCE_DIR}/web CACHE INTERNAL "")

# on the top directory too, a project using slope is built with the same flags
set(_dirs ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
list(REMOVE_DUPLICATES _dirs)
foreach(_d ${_dirs})
  # fmt calls malloc without declaring it, which only libc++ minds
  set_property(DIRECTORY ${_d} APPEND PROPERTY COMPILE_OPTIONS -fwasm-exceptions -msimd128
               "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdlib>")
  # recent Clang rejects the consteval format strings of fmt 10 (spdlog bundles it) and 11
  set_property(DIRECTORY ${_d} APPEND PROPERTY COMPILE_DEFINITIONS FMT_CONSTEVAL= FMT_USE_CONSTEVAL=0)
  set_property(DIRECTORY ${_d} APPEND PROPERTY INCLUDE_DIRECTORIES ${SLOPE_WEB_DIR}/include)
  set_property(DIRECTORY ${_d} APPEND PROPERTY LINK_OPTIONS -fwasm-exceptions
               -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=4GB
               -sSTACK_SIZE=4MB -sFORCE_FILESYSTEM=1 -sEXPORTED_RUNTIME_METHODS=FS,getExceptionMessage
               -sEXPORT_EXCEPTION_HANDLING_HELPERS=1)
endforeach()

add_library(glad INTERFACE)
target_include_directories(glad INTERFACE ${SLOPE_WEB_DIR}/include)
add_library(glfw INTERFACE)
target_compile_options(glfw INTERFACE -sUSE_GLFW=3)
target_link_options(glfw INTERFACE -sUSE_GLFW=3)

# polyscope, patched in the build tree so the shared cache stays pristine
CPMAddPackage(
  NAME polyscope
  VERSION 2.7.0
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
  # git and not patch, which Windows lacks. The ceiling hides the repository the build folder may be in.
  find_package(Git REQUIRED)
  execute_process(COMMAND ${CMAKE_COMMAND} -E env GIT_CEILING_DIRECTORIES=${CMAKE_BINARY_DIR}
                          ${GIT_EXECUTABLE} apply --ignore-whitespace ${SLOPE_WEB_DIR}/polyscope.patch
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
# Emscripten 6.0.3 crashes on some files of these two with SIMD at -O3, which they do not need
target_compile_options(imgui PRIVATE -mno-simd128)
target_compile_options(polyscope PRIVATE -mno-simd128)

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
