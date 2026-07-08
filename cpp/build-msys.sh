#!/usr/bin/env bash
set -euo pipefail

export PATH="/ucrt64/bin:/usr/bin:${PATH}"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT}/build"

cmake -S "${ROOT}" -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=/ucrt64/bin/g++.exe \
  -DCMAKE_PREFIX_PATH=/ucrt64

cmake --build "${BUILD_DIR}"

echo
echo "Built:"
echo "  ${BUILD_DIR}/cpp/epson_print_conf.exe      (CLI)"
echo "  ${BUILD_DIR}/cpp/find_printers.exe         (network discovery)"
echo "  ${BUILD_DIR}/cpp/epson_print_conf_gui.exe  (Qt6 GUI, if Qt6 found)"
