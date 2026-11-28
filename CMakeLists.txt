cmake_minimum_required(VERSION 3.16)
project(obj_phong_renderer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenGL REQUIRED)
find_package(glfw3 3.3 REQUIRED)
find_package(glm REQUIRED)
find_package(Threads REQUIRED)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/assets")
configure_file(assets/cube.obj assets/cube.obj COPYONLY)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders")
configure_file(shaders/vertex.glsl shaders/vertex.glsl COPYONLY)
configure_file(shaders/fragment.glsl shaders/fragment.glsl COPYONLY)

add_executable(obj_phong
    src/main.cpp
    src/obj.cpp
    src/polygon.cpp
    src/layout.cpp
)

target_link_libraries(obj_phong PRIVATE glfw OpenGL::GL glm::glm Threads::Threads)
target_compile_options(obj_phong PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic>
)
