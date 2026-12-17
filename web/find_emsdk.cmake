# Sets emsdk and node, empty when Emscripten is not installed.
set(emsdk)
set(node)
foreach(p "$ENV{EMSDK}" "$ENV{HOME}/emsdk" "$ENV{HOME}/dev/emsdk" "$ENV{USERPROFILE}/emsdk")
  file(TO_CMAKE_PATH "${p}" p)
  # emcc itself is emcc.exe on Windows
  if (NOT emsdk AND EXISTS "${p}/upstream/emscripten/emcc.py")
    # recent Windows versions have no bin/
    file(GLOB found "${p}/node/*/bin/node" "${p}/node/*/bin/node.exe" "${p}/node/*/node.exe")
    if (found)
      set(emsdk "${p}")
      list(GET found 0 node)
    endif()
  endif()
endforeach()
