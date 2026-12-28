cmake_minimum_required(VERSION 3.21)
project(MTApplication VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg)
if(EMSCRIPTEN)
    add_compile_options(-fexceptions)
    add_link_options(-fexceptions)
else()
    find_package(Qt6 REQUIRED COMPONENTS Multimedia Network)
endif()
if(MSVC)
    add_compile_options(/MP /utf-8)
endif()
qt_standard_project_setup()
add_library(mt_score STATIC src/Score.cpp src/midi2tab.cpp src/Document.cpp src/ScoreEdit.cpp)
target_compile_features(mt_score PUBLIC cxx_std_20)
target_link_libraries(mt_score PUBLIC Qt6::Core)
target_include_directories(mt_score PUBLIC src)
if(EMSCRIPTEN)
    add_subdirectory(src/web)
    return()
endif()
add_executable(mt-spectrum src/GuitarSpectrum.cpp)
target_compile_features(mt-spectrum PRIVATE cxx_std_20)
target_link_libraries(mt-spectrum PRIVATE Qt6::Core)
add_library(mt_editor STATIC
    src/gui/AgentPanel.cpp
    src/gui/Arrangement.cpp
    src/gui/MainWindow.cpp
    src/gui/MainWindow.h
    src/gui/Views.cpp
    src/gui/StaffRhythm.cpp
    src/gui/MuseEngraving.cpp
    src/gui/Tuning.cpp
    src/gui/Metronome.cpp
    src/gui/Transport.cpp
    src/gui/JazzSampler.cpp
    src/gui/Studio.cpp
    src/gui/Studio.h
)
target_link_libraries(mt_editor PUBLIC Qt6::Widgets Qt6::Multimedia Qt6::Svg Qt6::Network mt_score winmm)
qt_add_executable(MTApplication WIN32 src/main.cpp src/gui/mt.rc)
qt_add_resources(MTApplication "icons" PREFIX "/" BASE "src/gui" FILES src/gui/mt.ico)
set_target_properties(MTApplication PROPERTIES OUTPUT_NAME "MT Application")
target_compile_features(MTApplication PRIVATE cxx_std_20)
target_link_libraries(MTApplication PRIVATE mt_editor)
add_custom_target(mt_exchange ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/src/exchange.py"
        "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/exchange.py"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/src/guitar_evidence.py"
        "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/guitar_evidence.py"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/src/guitar_review.py"
        "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/guitar_review.py"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/src/guitar_passages.py"
        "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/guitar_passages.py"
)
set_target_properties(MTApplication PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
add_dependencies(MTApplication mt_exchange mt-spectrum)
if(YUE_DIR)
    add_subdirectory(src/vulkan)
    set_target_properties(mt-transcribe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
    add_dependencies(MTApplication mt-transcribe mt-fret)
endif()
add_custom_command(TARGET MTApplication POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/TuxGuitar-LICENSE.txt"
        "$<TARGET_FILE_DIR:MTApplication>/TuxGuitar-LICENSE.txt"
)

option(MT_TESTS "Build editor regression checks" OFF)
if(MT_TESTS)
    enable_testing()
    add_executable(score_check tests/score_check.cpp)
    target_link_libraries(score_check PRIVATE mt_score)
    add_test(NAME score COMMAND score_check)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(editor_check tests/editor_check.cpp)
    add_dependencies(editor_check mt_exchange)
    set_target_properties(editor_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
    target_link_libraries(editor_check PRIVATE mt_editor Qt6::Test)
    qt_add_resources(editor_check "music_test" PREFIX "/" BASE "src/gui" FILES src/gui/Leland.otf src/gui/click.wav src/gui/click-accent.wav src/gui/chevron-up.svg src/gui/chevron-down.svg)
    if(TARGET mt-fret)
        add_dependencies(editor_check mt-fret)
    endif()
    add_test(NAME editor COMMAND editor_check)
    add_executable(jazz_check tests/jazz_check.cpp)
    target_link_libraries(jazz_check PRIVATE mt_editor Qt6::Test)
    add_test(NAME jazz COMMAND jazz_check)
    set_tests_properties(editor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

qt_add_resources(MTApplication "music" PREFIX "/" BASE "src/gui" FILES src/gui/Leland.otf src/gui/Leland-LICENSE.txt src/gui/click.wav src/gui/click-accent.wav src/gui/chevron-up.svg src/gui/chevron-down.svg)
