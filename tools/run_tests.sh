#!/usr/bin/env bash
# Build the host configuration and run all automated tests (unit + integration).
# Usage: tools/run_tests.sh            (from the repository root, Git Bash or Linux)
set -euo pipefail
cd "$(dirname "$0")/.."

cmake --preset host
cmake --build --preset host
ctest --preset host
