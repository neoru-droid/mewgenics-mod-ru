#!/bin/sh
set -eu

# Reproducible MinGW-w64 build script for Dr. Beanies' Live Lab (version.dll)
# Usage:
#   ./build.sh        # builds EN-only version.dll (matches Mewgenics-GeneticsLab-v1.0.zip)
#   ./build.sh en     # builds EN-only version.dll (-DMEW_EN_ONLY=1)
#   ./build.sh ru     # builds bilingual RU | EN version.dll

MODE="${1:-en}"
CC="${CC:-x86_64-w64-mingw32-gcc}"
BUILD_DIR="${BUILD_DIR:-build}"
SQLITE_VER="3490100"
SQLITE_YEAR="2025"
SQLITE_ZIP="sqlite-amalgamation-${SQLITE_VER}.zip"
SQLITE_URL="https://www.sqlite.org/${SQLITE_YEAR}/${SQLITE_ZIP}"
SQLITE_SHA256="6cebd1d8403fc58c30e93939b246f3e6e58d0765a5cd50546f16c00fd805d2c3"
SQLITE_DIR="${BUILD_DIR}/sqlite-amalgamation-${SQLITE_VER}"

case "$MODE" in
  en) EXTRA_CFLAGS="-DMEW_EN_ONLY=1" ;;
  ru) EXTRA_CFLAGS="" ;;
  *)
    echo "Unknown mode: $MODE (use 'en' or 'ru')" >&2
    exit 1
    ;;
esac

if ! command -v "$CC" >/dev/null 2>&1; then
  echo "Missing compiler: $CC (install mingw-w64)" >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"

if [ ! -f "${SQLITE_DIR}/sqlite3.c" ]; then
  if [ ! -f "${BUILD_DIR}/${SQLITE_ZIP}" ]; then
    echo "Downloading SQLite ${SQLITE_VER} amalgamation..."
    curl -fsSL "$SQLITE_URL" -o "${BUILD_DIR}/${SQLITE_ZIP}"
  fi
  if command -v sha256sum >/dev/null 2>&1; then
    ACTUAL_SHA="$(sha256sum "${BUILD_DIR}/${SQLITE_ZIP}" | awk '{print $1}')"
  else
    ACTUAL_SHA="$(shasum -a 256 "${BUILD_DIR}/${SQLITE_ZIP}" | awk '{print $1}')"
  fi
  if [ "$ACTUAL_SHA" != "$SQLITE_SHA256" ]; then
    echo "SQLite zip SHA-256 mismatch: $ACTUAL_SHA" >&2
    exit 1
  fi
  unzip -qo "${BUILD_DIR}/${SQLITE_ZIP}" -d "$BUILD_DIR"
fi

if [ ! -f "${BUILD_DIR}/sqlite3.o" ]; then
  echo "Compiling sqlite3.o..."
  "$CC" -O2 -DSQLITE_OMIT_LOAD_EXTENSION -c "${SQLITE_DIR}/sqlite3.c" -o "${BUILD_DIR}/sqlite3.o"
fi

echo "Building ${BUILD_DIR}/version.dll (${MODE})..."
# shellcheck disable=SC2086
"$CC" -O2 -s -shared -Wall -Wextra $EXTRA_CFLAGS -I"$SQLITE_DIR" \
  src/version_proxy.c \
  src/mew_overlay.c \
  src/mew_live.c \
  src/mew_save.c \
  src/mew_lz4.c \
  "${BUILD_DIR}/sqlite3.o" \
  src/version.def \
  -o "${BUILD_DIR}/version.dll" \
  -lgdi32 -lgdiplus -luser32 -lkernel32 \
  -Wl,--enable-stdcall-fixup

echo "Done: ${BUILD_DIR}/version.dll"
