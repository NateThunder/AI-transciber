cmake_minimum_required(VERSION 3.21)
project(MTApplication VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()
qt_add_executable(MTApplication WIN32
    src/main.cpp
    src/gui/MainWindow.cpp
    src/gui/MainWindow.h
)
set_target_properties(MTApplication PROPERTIES OUTPUT_NAME "MT Application")
target_compile_features(MTApplication PRIVATE cxx_std_20)
target_link_libraries(MTApplication PRIVATE Qt6::Widgets)

