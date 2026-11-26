#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
SRC_DIR="/home/kali/src/upstream/dr_libs"
OUT_DIR="$PROJECT_DIR/build"

mkdir -p "$OUT_DIR"

clang -g -O1 -fsanitize=fuzzer,address,undefined \
    -Wall -Wextra \
    -I"$SRC_DIR" \
    "$PROJECT_DIR/harness/fuzz_dr_wav.c" \
    -lm \
    -o "$OUT_DIR/fuzz_dr_wav_upstream"

echo "Built: $OUT_DIR/fuzz_dr_wav_upstream"
