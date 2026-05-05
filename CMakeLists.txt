cmake_minimum_required(VERSION 3.20)
project(ImageProcessor VERSION 1.0 LANGUAGES CXX)

# Global standard: C++17 (required by Qt6).
# The Pure-C++ algorithm translation unit is forced to C++98 below
# via set_source_files_properties().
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
# Threads::Threads -> POSIX pthread on macOS/Linux.
# Pipeline.cpp uses pthread_* directly; this target exports the right
# compile/link flags (-pthread) without us hardcoding them.
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

set(SOURCES
    src/main.cpp
    src/MainWindow.cpp
    src/ImageProcessor.cpp
    src/PureCV.cpp
    src/Pipeline.cpp
)

set(HEADERS
    src/MainWindow.h
    src/ImageProcessor.h
    src/PureCV.h
    src/Pipeline.h
)

qt_add_executable(ImageProcessor
    ${SOURCES}
    ${HEADERS}
)

# Force the pure-C++ algorithm file to be compiled as strict C++98.
#
# CMake's per-source CXX_STANDARD property is unreliable in some
# generator/version combinations (the global CXX_STANDARD wins), so
# we additionally inject the flag directly. -Wno-deprecated silences
# warnings that fire on perfectly legal C++98 idioms when mixed with
# the modern toolchain headers.
set_source_files_properties(src/PureCV.cpp src/Pipeline.cpp PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    # Strict C++98: any post-98 feature is a hard error.
    # -Wno-deprecated silences libc++ noise that fires on legal C++98.
    COMPILE_OPTIONS "-std=c++98;-Wno-deprecated;-Werror=c++11-extensions;-Werror=c++14-extensions;-Werror=c++17-extensions"
)

target_link_libraries(ImageProcessor
    PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets
    PRIVATE ${OpenCV_LIBS}
    PRIVATE Threads::Threads
)

target_include_directories(ImageProcessor PRIVATE
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_SOURCE_DIR}/src
)
