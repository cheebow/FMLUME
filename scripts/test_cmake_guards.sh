#!/bin/zsh
# Tests the configure-time guards of CMakeLists.txt (LEGACY-014, CLAUDE.md "ビルドと検証").
# Only configures; nothing is built, so nothing can be copied.
#   scripts/test_cmake_guards.sh [work folder]
# Without a work folder a temporary one is created and removed at the end. With one, only the
# cmake-guard-* folders inside it are created and removed.
# Checks that the wrong ways of passing options stop with a non-zero exit and generate no copy
# step, and that the right ways (auto-copy OFF) pass.
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${1:-}"
OWN_WORK=0

if [ -z "$WORK" ]; then
    WORK="$(mktemp -d "${TMPDIR:-/tmp}/fmlume-cmake-guards.XXXXXX")"
    OWN_WORK=1
fi

mkdir -p "$WORK"
failures=0
count=0

# expect <stop|pass> <description> <cmake arguments...>
expect() {
    local want="$1" label="$2"; shift 2
    count=$((count + 1))
    local build="$WORK/cmake-guard-$count"
    rm -rf "$build"
    cmake -S "$ROOT" -B "$build" -G "Unix Makefiles" "$@" > "$build.log" 2>&1
    local code=$?
    local copies=0

    if grep -rlq -e 'copyDir.cmake' -e 'Audio/Plug-Ins' "$build" --include='*.make' --include='Makefile' 2>/dev/null; then
        copies=1
    fi

    if [ "$want" = stop ]; then
        if [ $code -ne 0 ] && [ $copies -eq 0 ]; then
            echo "ok    stopped: $label"
        else
            echo "FAIL  not stopped (exit $code, copy step generated: $copies): $label"
            failures=$((failures + 1))
        fi
    else
        if [ $code -eq 0 ] && [ $copies -eq 0 ] && grep -qx 'FMLUME_COPY_PLUGIN:BOOL=OFF' "$build/CMakeCache.txt"; then
            echo "ok    passed:  $label"
        else
            echo "FAIL  expected a clean configure with auto-copy OFF (exit $code, copy step generated: $copies): $label"
            tail -5 "$build.log"
            failures=$((failures + 1))
        fi
    fi

    rm -rf "$build" "$build.log"
}

# Several options in one string (zsh does not split an unquoted variable; the quotes make the same shape here)
expect stop "merged string, FMLUME_COPY_PLUGIN first" \
    "-DFMLUME_COPY_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release -DJUCE_COPY_PLUGIN_AFTER_BUILD=OFF"
expect stop "merged string, FMLUME_COPY_PLUGIN not first (CMAKE_BUILD_TYPE first)" \
    "-DCMAKE_BUILD_TYPE=Release -DFMLUME_COPY_PLUGIN=OFF -DJUCE_COPY_PLUGIN_AFTER_BUILD=OFF"
expect stop "merged string, FMLUME_COPY_PLUGIN last" \
    "-DFMLUME_BUILD_TESTS=ON -DFMLUME_DEV_BUILD=ON -DFMLUME_COPY_PLUGIN=OFF"
expect stop "merged string with typed options" \
    "-DCMAKE_BUILD_TYPE:STRING=Release -DFMLUME_COPY_PLUGIN:BOOL=OFF"
expect stop "merged string in the middle of separate arguments" \
    -DFMLUME_BUILD_TESTS=ON "-DCMAKE_BUILD_TYPE=Release -DFMLUME_COPY_PLUGIN=OFF"

# A space between -D and the name (cmake accepts "-D name=value", so the rest of a merged string lands in the first value)
expect stop "merged string, a space after every -D" \
    "-D CMAKE_BUILD_TYPE=Release -D FMLUME_COPY_PLUGIN=OFF"
expect stop "merged string, a space after the second -D only" \
    "-DCMAKE_BUILD_TYPE=Release -D FMLUME_COPY_PLUGIN=OFF"

# The value is not ON / OFF
expect stop "FMLUME_COPY_PLUGIN=1" -DFMLUME_COPY_PLUGIN=1
expect stop "FMLUME_COPY_PLUGIN=off (lower case)" -DFMLUME_COPY_PLUGIN=off
expect stop "FMLUME_COPY_PLUGIN=FALSE" -DFMLUME_COPY_PLUGIN=FALSE
expect stop "FMLUME_COPY_PLUGIN empty" -DFMLUME_COPY_PLUGIN=

# Release identity + auto-copy ON
expect stop "release identity with auto-copy ON" -DFMLUME_DEV_BUILD=OFF -DFMLUME_COPY_PLUGIN=ON
expect stop "release identity with the default auto-copy" -DFMLUME_DEV_BUILD=OFF

# The right ways
expect pass "separate arguments, auto-copy OFF (development identity)" \
    -DCMAKE_BUILD_TYPE=Release -DFMLUME_COPY_PLUGIN=OFF -DJUCE_COPY_PLUGIN_AFTER_BUILD=OFF
expect pass "separate arguments, auto-copy OFF (release identity, universal: as scripts/package.sh)" \
    -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DFMLUME_DEV_BUILD=OFF -DFMLUME_COPY_PLUGIN=OFF -DFMLUME_BUILD_TESTS=OFF
expect pass "sanitizer flags with spaces in one value, auto-copy OFF" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DFMLUME_COPY_PLUGIN=OFF "-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer -g"
expect pass "core only (no plug-in), auto-copy OFF" \
    -DCMAKE_BUILD_TYPE=Release -DFMLUME_BUILD_PLUGIN=OFF -DFMLUME_COPY_PLUGIN=OFF

[ $OWN_WORK -eq 1 ] && rmdir "$WORK" 2>/dev/null

if [ $failures -ne 0 ]; then
    echo "$failures of $count checks FAILED"
    exit 1
fi

echo "all $count checks passed"
