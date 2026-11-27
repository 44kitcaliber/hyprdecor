#!/bin/sh
# Build and run the window plugin's offline unit tests.
#
# These cover the pure helpers in src/WindowMath.hpp: placement geometry,
# title-bar metrics and ordering, and the plugin's small state-file parsers.
# They need only a C++ compiler — no Hyprland headers, no compositor.
set -eu

here=$(CDPATH= cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/window-math.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

cxx=${CXX:-g++}
"$cxx" -std=c++20 -O2 -Wall -Wextra -I"$here/../src" "$here/window-math.test.cpp" -o "$work/window-math.test"
"$work/window-math.test"
