add_library(sampling_lab_core STATIC
    src/lab_types.cpp
    src/lab_experiments.cpp
    src/lab_logger.cpp
    src/lab_executor.cpp
    src/lab_config.cpp
    src/lab_capture.cpp
    src/lab_visual.cpp
    src/lab_replay.cpp
    src/lab_zip.cpp
    src/lab_report.cpp
    src/lab_sampling.cpp
    src/lab_pipeline.cpp
)

target_include_directories(sampling_lab_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sampling_lab_core PUBLIC
    mapdrawer_core
    user32
    gdi32
    gdiplus
    shell32
    winmm
    advapi32
    ole32
)

target_compile_features(sampling_lab_core PUBLIC cxx_std_17)

add_executable(MapDrawerSamplingLab WIN32
    src/lab_main.cpp
    src/lab_app.cpp
    src/lab.rc
)

target_link_libraries(MapDrawerSamplingLab PRIVATE
    sampling_lab_core
    gdiplus
    comctl32
    comdlg32
)

add_executable(sampling_lab_tests
    tests/sampling_lab_tests.cpp
)

target_link_libraries(sampling_lab_tests PRIVATE
    sampling_lab_core
)

if(MSVC)
    foreach(tgt sampling_lab_core MapDrawerSamplingLab sampling_lab_tests)
        target_compile_options(${tgt} PRIVATE /W4 /WX /utf-8 /EHsc $<$<CONFIG:Release>:/O1 /Os /GL>)
    endforeach()
    set_target_properties(MapDrawerSamplingLab PROPERTIES
        LINK_FLAGS_RELEASE "/OPT:REF /OPT:ICF /LTCG"
    )
    set_target_properties(sampling_lab_tests PROPERTIES
        LINK_FLAGS_RELEASE "/OPT:REF /OPT:ICF /LTCG"
    )
endif()

add_test(NAME sampling_lab_tests COMMAND sampling_lab_tests)
add_executable(lab_visual_fixture tests/lab_visual_fixture.cpp)
target_link_libraries(lab_visual_fixture PRIVATE sampling_lab_core)
add_test(NAME lab_visual_fixture COMMAND lab_visual_fixture)
add_executable(lab_sampling_fixture tests/lab_sampling_fixture.cpp)
target_link_libraries(lab_sampling_fixture PRIVATE sampling_lab_core)
add_test(NAME lab_sampling_fixture COMMAND lab_sampling_fixture)
add_executable(replay_zip_fixture tests/replay_zip_fixture.cpp)
target_link_libraries(replay_zip_fixture PRIVATE sampling_lab_core)
add_test(NAME replay_zip_fixture COMMAND replay_zip_fixture)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_executable(sampling_session_fixture tests/session_fixture.cpp)
    target_link_libraries(sampling_session_fixture PRIVATE sampling_lab_core)
    add_test(NAME sampling_session_archive COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_session_archive.py $<TARGET_FILE:sampling_session_fixture>)
endif()
