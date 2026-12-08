cmake_minimum_required(VERSION 4.4)
project(MinesweeperCLI VERSION 0.0.1 LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED True)
set(CMAKE_C_EXTENSIONS False)
set(CMAKE_EXPORT_COMPILE_COMMANDS True)

add_executable(minesweeper
    src/main.c
)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(minesweeper PRIVATE
        -Wall -Wextra -Wpedantic -g -O0
        -fsanitize=address,undefined
        # -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
    )
    target_link_options(minesweeper PRIVATE
        -fsanitize=address,undefined
    )
endif()

target_sources(minesweeper
  PRIVATE
    src/termbuf.c
)

