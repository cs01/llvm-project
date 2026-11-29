#!/bin/bash
# For the judge self-test in check.sh: plain clang that accepts anything, standing in for Safe C.
args=(); for a in "$@"; do [ "$a" = -fsafe-c ] || args+=("$a"); done
exec /usr/bin/clang -isysroot "$(xcrun --show-sdk-path)" -include "$(dirname "$0")/../../../../safe-c-std/safec.h" "${args[@]}"
