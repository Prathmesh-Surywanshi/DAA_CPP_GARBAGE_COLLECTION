#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
work="$root/build/sanitizers"
mkdir -p "$work"
cd "$work"
export ASAN_OPTIONS="detect_leaks=1:halt_on_error=1"
export UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"
# Conservative demos scan machine words and intentionally leave allocations outstanding.
# The plain-code baseline has a separate Valgrind check.
for source in "$root"/tests/tests.cpp "$root"/playground/my_code.cpp "$root"/playground/template_blank.cpp "$root"/examples/*.cpp "$root"/bench/benchmarks.cpp; do
    name=$(basename "$source" .cpp)
    echo "ASan+UBSan $name"
    compiler=${CXX:-g++}
    "$compiler" -std=c++17 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined \
        -fno-sanitize-recover=all -I"$root/include" "$source" -o "$name"
    "./$name" > "$name.txt"
    if [ "$name" = tests ]; then cat tests.txt; fi
done
echo "All instrumented programs exited successfully."
