cmake_minimum_required(VERSION 3.20)
project(ImageProcessor VERSION 1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt 자동 처리 (MOC, UIC, RCC)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Qt6, OpenCV 패키지 탐색
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
find_package(OpenCV REQUIRED)

# 소스 파일
set(SOURCES
    src/main.cpp
    src/MainWindow.cpp
    src/ImageProcessor.cpp
)

set(HEADERS
    src/MainWindow.h
    src/ImageProcessor.h
)

# 실행 파일 생성
qt_add_executable(ImageProcessor
    ${SOURCES}
    ${HEADERS}
)

# 라이브러리 링크
target_link_libraries(ImageProcessor
    PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets
    PRIVATE ${OpenCV_LIBS}
)

# include 경로
target_include_directories(ImageProcessor PRIVATE
    ${OpenCV_INCLUDE_DIRS}
    src/
)cmake_minimum_required(VERSION 3.20)
project(ImageProcessor VERSION 1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt 자동 처리 (MOC, UIC, RCC)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Qt6, OpenCV 패키지 탐색
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
find_package(OpenCV REQUIRED)

# 소스 파일
set(SOURCES
    src/main.cpp
    src/MainWindow.cpp
    src/ImageProcessor.cpp
)

set(HEADERS
    src/MainWindow.h
    src/ImageProcessor.h
)

# 실행 파일 생성
qt_add_executable(ImageProcessor
    ${SOURCES}
    ${HEADERS}
)

# 라이브러리 링크
target_link_libraries(ImageProcessor
    PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets
    PRIVATE ${OpenCV_LIBS}
)

# include 경로
target_include_directories(ImageProcessor PRIVATE
    ${OpenCV_INCLUDE_DIRS}
    src/
)
