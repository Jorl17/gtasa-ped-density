#!/bin/sh
# Builds AppRecipes.PedDensity.asi and its test. The 32-bit clang of llvm-mingw must be in PATH.
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-clang -O2 -Wall -Wextra -Werror -shared -static -s -o AppRecipes.PedDensity.asi ped_density.c
i686-w64-mingw32-clang -O1 -w -static -Wl,--image-base=0x400000,--no-dynamicbase -o test_ped_density.exe test_ped_density.c
