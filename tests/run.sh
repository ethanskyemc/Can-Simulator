#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
test_dir="$(mktemp -d)"
trap 'rm -rf "$test_dir"' EXIT HUP INT TERM
"${PYTHON:-python3}" tools/dbc_compiler.py --check
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic -I firmware \
    tests/core.cpp firmware/can/SignalEncoder.cpp firmware/can/MessageScheduler.cpp \
    firmware/diagnostics/Obd2.cpp -o "$test_dir/core"
"$test_dir/core"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic -I firmware \
    tests/diagnostics.cpp firmware/diagnostics/Diagnostics.cpp firmware/diagnostics/IsoTp.cpp \
    firmware/diagnostics/Obd2.cpp -o "$test_dir/diagnostics"
"$test_dir/diagnostics"
