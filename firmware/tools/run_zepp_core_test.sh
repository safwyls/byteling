#!/bin/sh
# Checks that the JS build of the rules (what the Zepp watch runs) behaves exactly like the C++:
# the same script on both, every pet and history byte compared after each step.
# Run build_zepp_core.sh first.
set -e
cd "$(dirname "$0")/.."
t=${TMPDIR:-/tmp}
g++ -O1 -std=c++17 -Wall -fsanitize=address,undefined -Ibyteling zepp/tools/core_native.cpp zepp/core/zepp_core.cpp \
  byteling/pet.cpp byteling/species.cpp byteling/battle.cpp byteling/history.cpp byteling/settings.cpp \
  -o "$t/zepp_core_native"
"$t/zepp_core_native" zepp/tools/script.txt > "$t/zepp_native.txt"
node zepp/tools/core_test.mjs zepp/tools/script.txt > "$t/zepp_js.txt"
if diff "$t/zepp_native.txt" "$t/zepp_js.txt"; then
  echo "zepp core: JS matches native ($(wc -l < "$t/zepp_js.txt") steps)"
else
  echo "zepp core: JS and native differ" >&2
  exit 1
fi
