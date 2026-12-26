cmake_minimum_required(VERSION 3.21)
project(MTTranscribe LANGUAGES CXX)
find_package(Vulkan REQUIRED)
set(YUE_DIR "" CACHE PATH "yue2.cpp with a Release build-vulkan tree")
set(build "${YUE_DIR}/build-vulkan")
set(ggml "${build}/ggml/src")
add_executable(mt-transcribe events.cpp)
target_compile_features(mt-transcribe PRIVATE cxx_std_17)
target_compile_definitions(mt-transcribe PRIVATE GGML_MAX_NAME=128 GGML_USE_CPU GGML_USE_VULKAN _CRT_SECURE_NO_WARNINGS)
target_include_directories(mt-transcribe PRIVATE "${YUE_DIR}" "${YUE_DIR}/src" "${build}"
    "${YUE_DIR}/vendor/yyjson" "${YUE_DIR}/ggml/include")
target_link_libraries(mt-transcribe PRIVATE "${build}/Release/yyjson.lib" Vulkan::Vulkan
    "${ggml}/Release/ggml.lib" "${ggml}/Release/ggml-base.lib" "${ggml}/Release/ggml-cpu.lib"
    "${ggml}/ggml-vulkan/Release/ggml-vulkan.lib")
# Open Fret uses the same ggml build as the transcription engine.
if(TARGET Qt6::Core)
    include(OpenFret.cmake)
    add_executable(mt-fret fret.cpp)
    target_compile_features(mt-fret PRIVATE cxx_std_20)
    target_include_directories(mt-fret PRIVATE "${YUE_DIR}/ggml/include")
    target_compile_definitions(mt-fret PRIVATE GGML_MAX_NAME=128)
    target_link_libraries(mt-fret PRIVATE Qt6::Core Vulkan::Vulkan
        "${ggml}/Release/ggml.lib" "${ggml}/Release/ggml-base.lib" "${ggml}/Release/ggml-cpu.lib"
        "${ggml}/ggml-vulkan/Release/ggml-vulkan.lib")
    set_target_properties(mt-fret PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
    set(cache_dir "${CMAKE_SOURCE_DIR}/models/open-fret")
    set(model_dir "${CMAKE_BINARY_DIR}/$<CONFIG>/open-fret")
    add_custom_target(fret_assets
        COMMAND ${CMAKE_COMMAND} -E make_directory "${model_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${cache_dir}/model.safetensors"
            "${cache_dir}/tokenizer.json" "${cache_dir}/README.md" "${model_dir}")
    add_dependencies(mt-fret fret_assets)
endif()
