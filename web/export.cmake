# Run by a deck's --export_web: builds the deck for the browser, then packs it.
set(web ${BUILD}/web)

# where is Emscripten
set(places $ENV{EMSDK} $ENV{HOME}/emsdk $ENV{HOME}/dev/emsdk $ENV{USERPROFILE}/emsdk)
foreach(p ${places})
  if (EXISTS ${p}/upstream/emscripten/emcc AND NOT emsdk)
    set(emsdk ${p})
  endif()
endforeach()
if (NOT emsdk)
  message(FATAL_ERROR "--export_web needs Emscripten, the compiler for browsers (1.6 GB). Install it once with:
  git clone https://github.com/emscripten-core/emsdk ~/emsdk
  ~/emsdk/emsdk install latest
  ~/emsdk/emsdk activate latest
or set EMSDK to where it already is.")
endif()
file(GLOB node ${emsdk}/node/*/bin/node ${emsdk}/node/*/bin/node.exe)
list(GET node 0 node)
set(ENV{EM_CONFIG} ${emsdk}/.emscripten)

# the same project, with the same options
file(STRINGS ${BUILD}/CMakeCache.txt cache)
set(options)
foreach(line ${cache})
  if (line MATCHES "^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)")
    set(source ${CMAKE_MATCH_1})
  elseif (line MATCHES "^SLOPE_CONVERT:[A-Z]+=(.*)")
    set(convert ${CMAKE_MATCH_1})
  elseif (line MATCHES "^(CMAKE|POLYSCOPE|GLFW|SDL)_")
  elseif (line MATCHES "^[A-Za-z0-9_]+:(BOOL|UNINITIALIZED)=" OR line MATCHES "^[A-Za-z0-9_]+_SOURCE_DIR(_[A-Z0-9_]+)?:PATH=.")
    list(APPEND options "-D${line}")
  endif()
endforeach()

find_program(ninja ninja)
if (ninja)
  set(generator -G Ninja)
endif()
message("[web] building ${TARGET} for the browser, a few minutes the first time")
execute_process(
  COMMAND ${CMAKE_COMMAND} -S ${source} -B ${web} ${generator} ${options}
          -DCMAKE_TOOLCHAIN_FILE=${emsdk}/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake
          -DCMAKE_BUILD_TYPE=Release -DCMAKE_RUNTIME_OUTPUT_DIRECTORY=${web}/bin
  OUTPUT_FILE ${WORK}/build.log ERROR_FILE ${WORK}/build.log RESULT_VARIABLE rc)
if (NOT rc)
  cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
  execute_process(COMMAND ${CMAKE_COMMAND} --build ${web} --target ${TARGET} --parallel ${cores}
                  OUTPUT_FILE ${WORK}/build.log ERROR_FILE ${WORK}/build.log RESULT_VARIABLE rc)
endif()
if (rc)
  file(STRINGS ${WORK}/build.log errors REGEX "error:|CMake Error|undefined symbol")
  if (errors)
    list(SUBLIST errors 0 8 errors)
  endif()
  list(JOIN errors "\n" errors)
  message(FATAL_ERROR "the browser build failed, all of it is in ${WORK}/build.log\n${errors}")
endif()

# the picture shown until the reader starts the show
set(poster ${WORK}/poster.png)
if (convert)
  execute_process(COMMAND ${convert} ${poster} -resize "1600x>" -quality 88 ${WORK}/poster.jpg RESULT_VARIABLE rc)
  if (NOT rc)
    set(poster ${WORK}/poster.jpg)
  endif()
endif()

execute_process(
  COMMAND ${node} ${CMAKE_CURRENT_LIST_DIR}/pack.mjs ${PROJECT} ${TITLE} ${WORK}/latex ${poster} ${web}
          ${web}/bin/${TARGET} ${OUT}/${TARGET}
  RESULT_VARIABLE rc)
if (rc)
  message(FATAL_ERROR "the page could not be written")
endif()
