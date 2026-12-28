#!/bin/sh
# Builds and runs the standalone tests for the GameFuse multiplayer core, error catcher core and game files core.
# The cores (Source/GameFuse/Private/Multiplayer/Core, Source/GameFuse/Private/Errors/Core, Source/GameFuse/Private/Files/Core) are compiled the way an Unreal module
# compiles it: C++17, no exceptions, no RTTI, warnings (shadowing included) as errors.
#
#   Tests/Standalone/run_tests.sh            all tests (integration tests need node and game-fuse-rails)
#   Tests/Standalone/run_tests.sh --unit     unit tests only
#   Tests/Standalone/run_tests.sh <text>     tests whose name contains <text>
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
# (Relative paths from the repo root, so a folder name with a space in it does not split the compiler flags.)
cd "$ROOT"
HERE="Tests/Standalone"
CORE="Source/GameFuse/Private/Multiplayer/Core"
ERRORS="Source/GameFuse/Private/Errors/Core"
FILES="Source/GameFuse/Private/Files/Core"
BUILD="$HERE/build"
CXX="${CXX:-clang++}"
mkdir -p "$BUILD"

CORE_FLAGS="-std=c++17 -O1 -g -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Werror -fno-exceptions -fno-rtti"
TEST_FLAGS="-std=c++17 -O1 -g -Wall -Wextra -Werror -I$CORE -I$ERRORS -I$FILES "
export GFMP_REPO_ROOT="$ROOT"

OBJECTS=""
for SOURCE in "$CORE"/*.cpp; do
	OBJECT="$BUILD/core_$(basename "$SOURCE" .cpp).o"
	"$CXX" $CORE_FLAGS -c "$SOURCE" -o "$OBJECT"
	OBJECTS="$OBJECTS $OBJECT"
done
for SOURCE in "$ERRORS"/*.cpp; do
	OBJECT="$BUILD/errors_$(basename "$SOURCE" .cpp).o"
	"$CXX" $CORE_FLAGS -c "$SOURCE" -o "$OBJECT"
	OBJECTS="$OBJECTS $OBJECT"
done
for SOURCE in "$FILES"/*.cpp; do
	OBJECT="$BUILD/files_$(basename "$SOURCE" .cpp).o"
	"$CXX" $CORE_FLAGS -c "$SOURCE" -o "$OBJECT"
	OBJECTS="$OBJECTS $OBJECT"
done
for SOURCE in "$HERE"/*.cpp; do
	OBJECT="$BUILD/test_$(basename "$SOURCE" .cpp).o"
	"$CXX" $TEST_FLAGS -c "$SOURCE" -o "$OBJECT"
	OBJECTS="$OBJECTS $OBJECT"
done
"$CXX" -pthread $OBJECTS -o "$BUILD/gfmp_tests"
exec "$BUILD/gfmp_tests" "$@"
