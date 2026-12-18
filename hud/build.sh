#!/bin/bash
# Build en2-hud for the EntryNav2 head unit (ARMv7 hard-float, eglibc 2.15).
#
# Host build (for offline rendering):
#   HOST=1 ./build.sh
#   ./en2-hud-host --demo --theme green --lang en --assets ../assets/hud --dump /tmp/en.bgra
#
# Cross build requires:
#   SYS    old ARMhf sysroot (eglibc 2.15)
#   CAR    directory containing libfreetype.so.6 and libz.so.1 from the head unit
#   FTINC  old FreeType 2.4 headers (directory containing ft2build.h and freetype2/)
# Optional:
#   GCCLIBDIR  directory containing libgcc.a for the cross compiler
set -euo pipefail
cd "$(dirname "$0")"

CFLAGS=(-O2 -Wall -Wextra -Wno-unused-parameter -std=gnu11 -I../plugin -pthread)

if [ "${HOST:-0}" = "1" ]; then
    ${CC:-gcc} "${CFLAGS[@]}" -I/usr/include/freetype2 -o en2-hud-host en2_hud.c vmost_input.c \
        -lfreetype -lm -lrt -ldl -lpthread
    echo "built hud/en2-hud-host"
    exit 0
fi

: "${SYS:?Set SYS to the old ARMhf sysroot}"
: "${CAR:?Set CAR to the directory with libfreetype.so.6 and libz.so.1}"
: "${FTINC:?Set FTINC to the old FreeType 2.4 include directory}"
GCCLIBDIR=${GCCLIBDIR:-$(dirname "$(arm-linux-gnueabihf-gcc -print-libgcc-file-name)")}

clang --target=arm-linux-gnueabihf --sysroot="$SYS" -nostdlibinc \
    -isystem "$SYS/usr/include" -isystem "$SYS/usr/include/arm-linux-gnueabihf" \
    -isystem "$FTINC" -isystem "$FTINC/freetype2" \
    "${CFLAGS[@]}" -march=armv7-a -mfpu=neon -mfloat-abi=hard -fno-stack-protector \
    -c en2_hud.c -o en2_hud.o
clang --target=arm-linux-gnueabihf --sysroot="$SYS" -nostdlibinc \
    -isystem "$SYS/usr/include" -isystem "$SYS/usr/include/arm-linux-gnueabihf" \
    -isystem "$FTINC" -isystem "$FTINC/freetype2" \
    "${CFLAGS[@]}" -march=armv7-a -mfpu=neon -mfloat-abi=hard -fno-stack-protector \
    -c vmost_input.c -o vmost_input.o

arm-linux-gnueabihf-ld --sysroot="$SYS" -dynamic-linker /lib/ld-linux-armhf.so.3 \
    "$SYS/usr/lib/arm-linux-gnueabihf/crt1.o" "$SYS/usr/lib/arm-linux-gnueabihf/crti.o" \
    en2_hud.o vmost_input.o -L"$CAR" -l:libfreetype.so.6 -l:libz.so.1 \
    -L"$SYS/usr/lib/arm-linux-gnueabihf" -L"$SYS/lib/arm-linux-gnueabihf" \
    -L"$GCCLIBDIR" \
    -lc -l:libm.so.6 -l:librt.so.1 -l:libdl.so.2 -l:libpthread.so.0 -l:libgcc_s.so.1 -lgcc \
    "$SYS/usr/lib/arm-linux-gnueabihf/crtn.o" -o en2-hud
rm -f en2_hud.o vmost_input.o

echo "built hud/en2-hud"
arm-linux-gnueabihf-readelf -d en2-hud | grep NEEDED
echo "GLIBC symbol versions:"
arm-linux-gnueabihf-readelf -V en2-hud | grep -oE 'GLIBC_[0-9.]+' | sort -u
