find_package(Python 3.10 COMPONENTS Interpreter Development.Module ${SKBUILD_SABI_COMPONENT} REQUIRED)
find_package(nanobind CONFIG REQUIRED)

# the bindings of the official polyscope package, same polyscope version as slope
CPMAddPackage(
  NAME polyscope_py
  URL https://files.pythonhosted.org/packages/f5/dc/622c79b24104da8a8162d21e728e126cf86f8d44e9799d929e1a2ea4bf07/polyscope-2.6.1.tar.gz
  URL_HASH SHA256=f7806a951f8a16376adc431300e48f856808ee80ab5cb7597db055cbc3b6ab21
  DOWNLOAD_ONLY YES
)

# their module entry becomes a function, so slope and these bindings share one polyscope
set(_psb_core ${CMAKE_CURRENT_BINARY_DIR}/polyscope_bindings/core.cpp)
file(READ ${polyscope_py_SOURCE_DIR}/src/cpp/core.cpp _core)
string(REPLACE "NB_MODULE(polyscope_bindings, m) {" "void slope_bind_polyscope(nb::module_& m) {" _core "${_core}")
if (NOT EXISTS ${_psb_core})
  file(WRITE ${_psb_core} "${_core}")
else()
  file(READ ${_psb_core} _old)
  if (NOT _old STREQUAL _core)
    file(WRITE ${_psb_core} "${_core}")
  endif()
endif()

file(GLOB_RECURSE _psb_src ${polyscope_py_SOURCE_DIR}/src/cpp/*.cpp)
list(FILTER _psb_src EXCLUDE REGEX "/src/cpp/core\\.cpp$")

nanobind_add_module(_slope NB_STATIC STABLE_ABI src/module.cpp ${_psb_core} ${_psb_src})
target_include_directories(_slope PRIVATE ${polyscope_py_SOURCE_DIR}/src/cpp)
target_link_libraries(_slope PRIVATE slope)

install(TARGETS _slope LIBRARY DESTINATION slope COMPONENT python)
# read at run time, found next to the module once installed
install(DIRECTORY ${PROJECT_SOURCE_DIR}/src/shaders/ DESTINATION slope/shaders COMPONENT python
        FILES_MATCHING PATTERN "*.glsl")
install(DIRECTORY ${PROJECT_SOURCE_DIR}/src/docs/ DESTINATION slope/docs COMPONENT python
        FILES_MATCHING PATTERN "*.yaml")
install(DIRECTORY ${SLOPE_QUERY_BUILD_DIR}/ DESTINATION slope/queries COMPONENT python
        FILES_MATCHING PATTERN "*.scm")

# type stubs, so editors complete slope's API
set(_stubs ${CMAKE_CURRENT_BINARY_DIR}/stubs/_slope)
nanobind_add_stub(_slope_stub
  MODULE _slope RECURSIVE
  PYTHON_PATH $<TARGET_FILE_DIR:_slope>
  OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR}/stubs
  OUTPUT ${_stubs}/__init__.pyi ${_stubs}/polyscope_bindings/__init__.pyi
         ${_stubs}/polyscope_bindings/imgui.pyi ${_stubs}/polyscope_bindings/implot.pyi
  MARKER_FILE py.typed
  DEPENDS _slope)
install(DIRECTORY ${_stubs} DESTINATION slope COMPONENT python)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/py.typed DESTINATION slope COMPONENT python)
