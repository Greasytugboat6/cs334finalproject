cmake_minimum_required(VERSION 3.16)
project(procedural_kitbasher LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenGL REQUIRED)
find_package(glfw3 3.3 REQUIRED)
find_package(glm REQUIRED)
find_package(Threads REQUIRED)
find_package(JPEG REQUIRED)

add_executable(procedural_kitbasher
    src/cubemap.cpp
    src/config.cpp
    src/main.cpp
    src/obj.cpp
    src/polygon.cpp
    src/layout.cpp
)

target_link_libraries(procedural_kitbasher PRIVATE glfw OpenGL::GL glm::glm Threads::Threads JPEG::JPEG)
target_compile_options(procedural_kitbasher PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic>
)
