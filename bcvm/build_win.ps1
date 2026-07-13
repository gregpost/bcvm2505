#!/bin/bash
# build_win.sh - CMake build script for VS2019 Release
set -e
cmake --preset x64-Release && cmake --build --preset x64-Release --parallel 8