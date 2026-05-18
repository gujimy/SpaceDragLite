cmake_minimum_required(VERSION 3.20)
project(SpaceDragLite LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

set(OPENVR_ROOT ${CMAKE_SOURCE_DIR}/../OpenVR-AdvancedSettings/third-party/openvr)

add_executable(SpaceDragLite WIN32
    src/main.cpp
    resources/app.rc
)

target_compile_definitions(SpaceDragLite PRIVATE
    NOMINMAX
    UNICODE
    _UNICODE
)

target_include_directories(SpaceDragLite PRIVATE
    ${OPENVR_ROOT}/headers
)

target_link_libraries(SpaceDragLite PRIVATE
    nlohmann_json::nlohmann_json
    ${OPENVR_ROOT}/lib/win64/openvr_api.lib
    comctl32
    shell32
)

if(MSVC)
    target_compile_options(SpaceDragLite PRIVATE /W4 /O2 /GL /utf-8)
    target_link_options(SpaceDragLite PRIVATE /LTCG /OPT:REF /OPT:ICF)
endif()

if(WIN32)
    add_custom_command(TARGET SpaceDragLite POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${OPENVR_ROOT}/bin/win64/openvr_api.dll
            $<TARGET_FILE_DIR:SpaceDragLite>/openvr_api.dll
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/action_manifest.json
            $<TARGET_FILE_DIR:SpaceDragLite>/action_manifest.json
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/bindings.ini
            $<TARGET_FILE_DIR:SpaceDragLite>/bindings.ini
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/manifest.vrmanifest
            $<TARGET_FILE_DIR:SpaceDragLite>/manifest.vrmanifest
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/default_action_manifests
            $<TARGET_FILE_DIR:SpaceDragLite>/default_action_manifests
    )
endif()
