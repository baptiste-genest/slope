add_executable(test_latex test_latex.cpp)
target_link_libraries(test_latex PRIVATE slope)
add_test(NAME latex_compilation COMMAND test_latex)

add_executable(test_anchor test_anchor.cpp)
target_link_libraries(test_anchor PRIVATE slope)
add_test(NAME anchor_pos_persistence COMMAND test_anchor)

add_executable(test_paths test_paths.cpp)
target_link_libraries(test_paths PRIVATE slope)
add_test(NAME project_paths COMMAND test_paths)

add_executable(test_snippet test_snippet.cpp)
target_link_libraries(test_snippet PRIVATE slope)
add_test(NAME lua_snippets COMMAND test_snippet)

add_executable(test_params test_params.cpp)
target_link_libraries(test_params PRIVATE slope)
add_test(NAME params_write COMMAND test_params)

add_executable(test_deck_shader test_deck_shader.cpp)
target_link_libraries(test_deck_shader PRIVATE slope)
add_test(NAME deck_shader_inputs COMMAND test_deck_shader)

add_executable(test_shader_array test_shader_array.cpp)
target_link_libraries(test_shader_array PRIVATE slope)
add_test(NAME shader_array_uniforms COMMAND test_shader_array)
add_test(NAME shader_array_uniforms_gl33 COMMAND test_shader_array gl33)
set_tests_properties(shader_array_uniforms shader_array_uniforms_gl33 PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_keyframe_phase test_keyframe_phase.cpp)
target_link_libraries(test_keyframe_phase PRIVATE slope)
add_test(NAME keyframe_phase COMMAND test_keyframe_phase)

add_executable(test_export test_export.cpp)
target_link_libraries(test_export PRIVATE slope)
target_compile_definitions(test_export PRIVATE SLOPE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME export_pipeline COMMAND test_export)
# reported by the test when no OpenGL context can be created, see test_export.cpp
set_tests_properties(export_pipeline PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_video_encoder test_video_encoder.cpp)
target_link_libraries(test_video_encoder PRIVATE slope)
add_test(NAME video_encoder COMMAND test_video_encoder)
add_test(NAME video_encoder_failure COMMAND test_video_encoder failure)
set_tests_properties(video_encoder video_encoder_failure PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_exit_without_window test_exit_without_window.cpp)
target_link_libraries(test_exit_without_window PRIVATE slope)
add_test(NAME exit_without_window COMMAND test_exit_without_window)
add_test(NAME exit_without_display COMMAND test_exit_without_window no_display)
set_tests_properties(exit_without_window exit_without_display PROPERTIES SKIP_RETURN_CODE 125)
set_tests_properties(exit_without_display PROPERTIES ENVIRONMENT "DISPLAY=;WAYLAND_DISPLAY=")

add_executable(test_slow_transition test_slow_transition.cpp)
target_link_libraries(test_slow_transition PRIVATE slope)
add_test(NAME slow_transition COMMAND test_slow_transition)
set_tests_properties(slow_transition PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_label_suggest test_label_suggest.cpp)
target_link_libraries(test_label_suggest PRIVATE slope)
add_test(NAME label_suggest COMMAND test_label_suggest)

add_executable(test_deck_groups test_deck_groups.cpp)
target_link_libraries(test_deck_groups PRIVATE slope)
add_test(NAME deck_groups COMMAND test_deck_groups)

add_executable(test_sun test_sun.cpp)
target_link_libraries(test_sun PRIVATE slope)
add_test(NAME sun_and_shadows COMMAND test_sun)

add_executable(test_shadow_image test_shadow_image.cpp)
target_link_libraries(test_shadow_image PRIVATE slope)
add_test(NAME shadow_image COMMAND test_shadow_image)
set_tests_properties(shadow_image PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_viewports test_viewports.cpp)
target_link_libraries(test_viewports PRIVATE slope)
add_test(NAME viewports COMMAND test_viewports)
set_tests_properties(viewports PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_deck_arrow_replace test_deck_arrow_replace.cpp)
target_link_libraries(test_deck_arrow_replace PRIVATE slope)
add_test(NAME deck_arrow_replace COMMAND test_deck_arrow_replace)

add_executable(test_web_glsl test_web_glsl.cpp)
add_test(NAME web_glsl COMMAND test_web_glsl)

# an exported page against the native show, in headless Chrome
add_executable(test_web_deck test_web_deck.cpp)
target_link_libraries(test_web_deck PRIVATE slope)
if (NOT EMSCRIPTEN)
  include(${PROJECT_SOURCE_DIR}/web/find_emsdk.cmake)
  if (node)
    add_test(NAME web_export COMMAND ${node} ${CMAKE_CURRENT_SOURCE_DIR}/web_export.mjs
             $<TARGET_FILE:test_web_deck> ${CMAKE_CURRENT_SOURCE_DIR}/web_deck ${CMAKE_CURRENT_BINARY_DIR}/web_export_test)
    # the first run builds slope for the browser
    set_tests_properties(web_export PROPERTIES SKIP_RETURN_CODE 125 TIMEOUT 1800 RUN_SERIAL ON)
  else()
    message(STATUS "web_export test left out, it needs Emscripten")
  endif()
endif()

add_executable(test_external_tools test_external_tools.cpp)
target_link_libraries(test_external_tools PRIVATE slope)
add_test(NAME external_tools COMMAND test_external_tools)
set_tests_properties(external_tools PROPERTIES SKIP_RETURN_CODE 125)

add_executable(test_deck_docs test_deck_docs.cpp)
target_link_libraries(test_deck_docs PRIVATE slope)
add_test(NAME deck_docs COMMAND test_deck_docs)

add_executable(test_boards test_boards.cpp)
target_link_libraries(test_boards PRIVATE slope)
add_test(NAME boards_with_same_name COMMAND test_boards)

add_executable(test_new_project test_new_project.cpp)
target_link_libraries(test_new_project PRIVATE slope)
add_test(NAME new_project COMMAND test_new_project)
