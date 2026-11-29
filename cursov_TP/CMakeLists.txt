cmake_minimum_required(VERSION 3.16)
project(ConsoleMusicStudio VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)      # для варианта DLL (тема 4)

option(BUILD_SHARED_LIBS "Собрать musiccore как динамическую библиотеку" OFF)

if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

find_package(Threads REQUIRED)

add_library(musiccore
        src/Theory.cpp src/Generator.cpp src/Synth.cpp src/Audio.cpp src/IO.cpp)
target_include_directories(musiccore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(musiccore PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(musiccore PUBLIC winmm)
endif()

add_executable(studio src/main.cpp src/Console.cpp)
target_link_libraries(studio PRIVATE musiccore)

if(MSVC)
    target_compile_options(musiccore PRIVATE /utf-8 /W4)
    target_compile_options(studio    PRIVATE /utf-8 /W4)
else()
    target_compile_options(musiccore PRIVATE -Wall -Wextra)
    target_compile_options(studio    PRIVATE -Wall -Wextra)
    if(MINGW AND NOT BUILD_SHARED_LIBS)
        # exe без зависимостей от libstdc++-6.dll / libwinpthread-1.dll
        target_link_options(studio PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

# exe и dll — в один каталог
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)