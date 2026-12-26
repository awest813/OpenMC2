set(TEST_SOURCES
    test_main.cpp
    test_audio.cpp
    test_csvfile.cpp
    test_damaged_files.cpp
    test_engine_options.cpp
    test_files.cpp
    test_font.cpp
    test_fixed_step.cpp
    test_framepool.cpp
    test_heap.cpp
    test_input.cpp
    test_jobs.cpp
    test_lz.cpp
    test_mipmap.cpp
    test_platform.cpp
    test_save_conversion.cpp
    ../code/savegame.cpp
    test_pqueue.cpp
    test_program_files.cpp
    test_random.cpp
    test_strings.cpp
    test_struct_layout.cpp
    test_timing.cpp
    test_ui_layout.cpp
    test_viewport.cpp
    test_stuff.cpp
    )

add_compile_definitions(DISABLE_GAMEOS_MAIN)

add_executable(mc2_tests ${TEST_SOURCES})
target_compile_definitions(mc2_tests PRIVATE MC2_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_include_directories(mc2_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty" "${CMAKE_CURRENT_SOURCE_DIR}/../mclib")
target_link_libraries(mc2_tests mclib stuff gameos windows ZLIB::ZLIB ${SDL2_LIBRARIES} SDL2_mixer::SDL2_mixer GLEW::GLEW OpenGL::GL ${ADDITIONAL_LIBS})

add_test(NAME mc2_tests COMMAND mc2_tests)

# needs a display and OpenGL, skipped where there is none (CI runs it under Xvfb)
add_executable(mc2_gl_tests test_gl_texture_lock.cpp)
target_include_directories(mc2_gl_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty")
target_link_libraries(mc2_gl_tests gameos windows ${SDL2_LIBRARIES} SDL2_mixer::SDL2_mixer GLEW::GLEW OpenGL::GL ${ADDITIONAL_LIBS})
add_test(NAME mc2_gl_tests COMMAND mc2_gl_tests)
set_tests_properties(mc2_gl_tests PROPERTIES SKIP_RETURN_CODE 77)

# draws with the game's renderer, which loads the shaders from the current directory
add_executable(mc2_render_tests test_gl_render.cpp)
target_include_directories(mc2_render_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty")
target_link_libraries(mc2_render_tests gameos windows ${SDL2_LIBRARIES} SDL2_mixer::SDL2_mixer GLEW::GLEW OpenGL::GL ${ADDITIONAL_LIBS})
add_test(NAME mc2_render_tests COMMAND mc2_render_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")
set_tests_properties(mc2_render_tests PROPERTIES SKIP_RETURN_CODE 77)
