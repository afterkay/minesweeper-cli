build_dir := "build"
bin       := build_dir + "/minesweeper"

default: build-debug

build-debug:
    cmake -S . -B {{build_dir}} -DCMAKE_BUILD_TYPE=Debug
    cmake --build {{build_dir}} --parallel

build-release:
    cmake -S . -B {{build_dir}} -DCMAKE_BUILD_TYPE=Release
    cmake --build {{build_dir}} --parallel

run *args: build-debug
    ./{{bin}} {{args}}

clean:
    cmake -E rm -rf {{build_dir}}

valgrind *args: build-debug
    valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes ./{{bin}} {{args}}
