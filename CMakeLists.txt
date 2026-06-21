cmake_minimum_required(VERSION 3.20)
project(dubshaker VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(FFmpeg REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core imgproc video)

add_executable(dubshaker
    src/main.cpp
    src/pipeline.cpp
    src/stabilizer.cpp
)

target_include_directories(dubshaker PRIVATE
    include
    ${FFMPEG_INCLUDE_DIRS}
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(dubshaker PRIVATE
    ${FFMPEG_LIBRARIES}
    ${OpenCV_LIBS}
)
