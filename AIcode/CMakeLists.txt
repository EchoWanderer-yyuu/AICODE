cmake_minimum_required(VERSION 3.16)
project(WebRTCVideoMonitor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ── Qt ──────────────────────────────────────────────────────────────────────────
find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets Network WebSockets)
# ── OpenCV ────────────────────────────────────────────────────────────────────
find_package(OpenCV REQUIRED)
# ── libdatachannel (WebRTC) ───────────────────────────────────────────────────
find_package(libdatachannel CONFIG)

add_executable(monitor_app
    src/main.cpp
    src/videocapturer.cpp
    src/videocapturer.h
    src/websocketserver.cpp
    src/websocketserver.h
    src/signaling.cpp
    src/signaling.h
)

target_link_libraries(monitor_app PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::WebSockets
    ${OpenCV_LIBS}
    datachannel-static
)

# Copy HTML assets to build directory
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/web DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/web)

install(TARGETS monitor_app DESTINATION bin)
