cmake_minimum_required(VERSION 3.16)
project(VideoMonitor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Qt
find_package(Qt5 REQUIRED COMPONENTS Core Network WebSockets)

# OpenCV
find_package(OpenCV REQUIRED)

add_executable(monitor_app
    src/main.cpp
    src/videocapturer.cpp
    src/videocapturer.h
    src/wsvideoserver.cpp
    src/wsvideoserver.h
)

target_include_directories(monitor_app PRIVATE ${OpenCV_INCLUDE_DIRS})

target_link_libraries(monitor_app PRIVATE
    Qt5::Core
    Qt5::Network
    Qt5::WebSockets
    ${OpenCV_LIBS}
)
