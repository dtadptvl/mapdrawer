add_library(sampling_lab_core STATIC
    src/lab_types.cpp
    src/lab_experiments.cpp
    src/lab_logger.cpp
    src/lab_executor.cpp
    src/lab_config.cpp
)

target_include_directories(sampling_lab_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sampling_lab_core PUBLIC
    mapdrawer_core
    user32
    gdi32
    shell32
    winmm
)

target_compile_features(sampling_lab_core PUBLIC cxx_std_17)

add_executable(MapDrawerSamplingLab WIN32
    src/lab_main.cpp
    src/lab_app.cpp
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
