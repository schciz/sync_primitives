cmake_minimum_required(VERSION 3.16)
project(sync_primitives LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(${PROJECT_NAME}
    src/main.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/headers
)

target_compile_options(${PROJECT_NAME} PRIVATE
    -g
    -fno-omit-frame-pointer
    # -fsanitize=undefined,thread
    -Wall
    -Wextra
    -pedantic-errors
    -Wshadow
    -Wnon-virtual-dtor
    -Wold-style-cast
    -Wcast-align
    -Woverloaded-virtual
    -Wconversion
    -Wsign-conversion
    -Wnull-dereference
    -Werror
)

# target_link_options(${PROJECT_NAME} PRIVATE
#     -fsanitize=undefined,thread
# )

