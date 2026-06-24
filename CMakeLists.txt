cmake_minimum_required(VERSION 3.20)
project(dubshaker VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# FFmpeg - pre-built
set(FFMPEG_ROOT "C:/REPO/ffmpeg" CACHE PATH "FFmpeg root directory")
add_library(ffmpeg_libs INTERFACE)
target_include_directories(ffmpeg_libs INTERFACE "${FFMPEG_ROOT}/include")
target_link_directories(ffmpeg_libs INTERFACE "${FFMPEG_ROOT}/lib")
target_link_libraries(ffmpeg_libs INTERFACE avcodec avformat avutil swscale swresample)

# OpenCV - pre-built
set(OpenCV_DIR "C:/REPO/cv/opencv/build/x64/vc16/lib" CACHE PATH "OpenCV cmake dir")
find_package(OpenCV REQUIRED COMPONENTS core imgproc video)

# CLI tool
add_executable(dubshaker
    src/main.cpp
    src/pipeline.cpp
    src/stabilizer.cpp
)
target_include_directories(dubshaker PRIVATE include ${OpenCV_INCLUDE_DIRS})
target_link_libraries(dubshaker PRIVATE ffmpeg_libs ${OpenCV_LIBS})

# GUI
add_executable(dubshaker_gui WIN32
    src/gui.cpp
)
target_link_libraries(dubshaker_gui PRIVATE comctl32 shlwapi)

# Copy DLLs to output
file(GLOB FFMPEG_DLLS "${FFMPEG_ROOT}/bin/*.dll")
file(GLOB OPENCV_DLLS "C:/REPO/cv/opencv/build/x64/vc16/bin/*.dll")
foreach(target dubshaker dubshaker_gui)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FFMPEG_DLLS} $<TARGET_FILE_DIR:${target}>
    )
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OPENCV_DLLS} $<TARGET_FILE_DIR:${target}>
    )
endforeach()
