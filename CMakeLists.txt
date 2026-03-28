cmake_minimum_required(VERSION 3.24)

project(HarborChat VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

find_package(asio CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(Opus CONFIG REQUIRED)

find_path(MINIAUDIO_INCLUDE_DIR miniaudio.h REQUIRED)
find_path(WEBVIEW2_INCLUDE_DIR WebView2.h REQUIRED)

if(NOT TARGET Opus::opus AND TARGET opus)
    add_library(Opus::opus ALIAS opus)
endif()

set(HARBORCHAT_CORE_SOURCES
    src/app/AppController.cpp
    src/app/PushToTalkBinding.cpp
    src/audio/AudioEngine.cpp
    src/audio/JitterBuffer.cpp
    src/client/VoiceClient.cpp
    src/config/AppConfig.cpp
    src/protocol/Protocol.cpp
    src/server/VoiceServer.cpp
    src/transport/MessageFraming.cpp
)

add_library(harborchat_core STATIC ${HARBORCHAT_CORE_SOURCES})

target_include_directories(
    harborchat_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    PRIVATE
        "${MINIAUDIO_INCLUDE_DIR}"
)

target_compile_definitions(
    harborchat_core
    PRIVATE
        ASIO_STANDALONE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _WIN32_WINNT=0x0A00
)

target_link_libraries(
    harborchat_core
    PUBLIC
        asio::asio
        nlohmann_json::nlohmann_json
        Opus::opus
    PRIVATE
        ws2_32
        winmm
        avrt
        bcrypt
        dbghelp
        ole32
        user32
        shell32
)

add_executable(
    harborchat
    WIN32
    src/app/main.cpp
    src/app/HarborChat.rc
    src/ui_bridge/WebViewApp.cpp
)

target_compile_definitions(
    harborchat
    PRIVATE
        NOMINMAX
        _WIN32_WINNT=0x0A00
)

target_include_directories(
    harborchat
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
        "${WEBVIEW2_INCLUDE_DIR}"
)

target_link_libraries(
    harborchat
    PRIVATE
        harborchat_core
)

add_custom_command(
    TARGET harborchat
    POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/ui"
            "$<TARGET_FILE_DIR:harborchat>/ui"
)
