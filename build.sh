#!/bin/sh
# Needs MinGW-w64 (Debian/Ubuntu: gcc-mingw-w64-i686, MSYS2: mingw-w64-i686-gcc)
# Winamp is a 32-bit program, so the plugin must be 32-bit too.
set -e
${CC:-i686-w64-mingw32-gcc} -O2 -Wall -Wextra -shared -static -static-libgcc \
  -Wl,--kill-at \
  -Wl,--major-subsystem-version=5,--minor-subsystem-version=1 \
  -Wl,--major-os-version=5,--minor-os-version=1 \
  -s -o gen_streamzetje.dll gen_streamzetje.c
