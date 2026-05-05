cmake_minimum_required(VERSION 3.20)
project(ImageProcessor VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Qt automatic processing (MOC, UIC, RCC)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Help CMake locate Homebrew Qt6 and OpenCV on Apple Silicon
if(APPLE)
    list(APPEND CMAKE_PREFIX_PATH
        "/opt/homebrew/opt/qt"
        "/opt/homebrew/opt/opencv"
    )
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
find_package(OpenCV REQUIRED)

set(SOURCES
    src/main.cpp
    src/MainWindow.cpp
    src/ImageProcessor.cpp
)

set(HEADERS
    src/MainWindow.h
    src/ImageProcessor.h
)

qt_add_executable(ImageProcessor
    ${SOURCES}
    ${HEADERS}
)

target_link_libraries(ImageProcessor
    PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets
    PRIVATE ${OpenCV_LIBS}
)

target_include_directories(ImageProcessor PRIVATE
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_SOURCE_DIR}/src
)
