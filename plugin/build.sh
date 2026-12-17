#!/bin/bash
# Build libEn2Info.so for the EntryNav2 head unit (ARMv7 hard-float, eglibc 2.15).
#
# Required environment:
#   SYS  old ARMhf sysroot (eglibc 2.15, libstdc++ 4.6 headers, libc dev libs)
#   CAR  directory containing libAppFramework.A.so and libCoreFramework.A.so
#        extracted from your own head unit (not included in this repository)
# Optional:
#   GCCLIBDIR  directory containing libgcc.a for the cross compiler
set -euo pipefail
cd "$(dirname "$0")"

: "${SYS:?Set SYS to the old ARMhf sysroot}"
: "${CAR:?Set CAR to the directory with libAppFramework.A.so and libCoreFramework.A.so}"
GCCLIBDIR=${GCCLIBDIR:-$(dirname "$(arm-linux-gnueabihf-gcc -print-libgcc-file-name)")}

python3 make_plugin_assets.py

clang++ --target=arm-linux-gnueabihf --sysroot="$SYS" -nostdlibinc \
    -isystem "$SYS/usr/include" -isystem "$SYS/usr/include/arm-linux-gnueabihf" \
    -isystem "$SYS/usr/include/c++/4.6" -isystem "$SYS/usr/include/c++/4.6/arm-linux-gnueabihf" \
    -std=gnu++98 -O2 -Wall -Wextra -Wno-unused-parameter \
    -march=armv7-a -mfpu=neon -mfloat-abi=hard -fPIC \
    -fvisibility=hidden -fvisibility-inlines-hidden -fno-exceptions -fno-rtti \
    -fno-stack-protector -fno-threadsafe-statics \
    -I"$(pwd)" -c en2_plugin.cpp -o en2_plugin.o

arm-linux-gnueabihf-ld --sysroot="$SYS" -shared -soname libEn2Info.so -o libEn2Info.so \
    "$SYS/usr/lib/arm-linux-gnueabihf/crti.o" en2_plugin.o \
    -L"$CAR" -l:libAppFramework.A.so -l:libCoreFramework.A.so \
    -L"$SYS/usr/lib/arm-linux-gnueabihf" -L"$SYS/lib/arm-linux-gnueabihf" \
    -L"$GCCLIBDIR" \
    -lc -l:libpthread.so.0 -l:libdl.so.2 -l:libstdc++.so.6 -l:libgcc_s.so.1 -lgcc \
    "$SYS/usr/lib/arm-linux-gnueabihf/crtn.o"
rm -f en2_plugin.o

echo "built plugin/libEn2Info.so"
arm-linux-gnueabihf-readelf -d libEn2Info.so | grep -E 'NEEDED|SONAME'
echo "GLIBC symbol versions:"
arm-linux-gnueabihf-readelf -V libEn2Info.so | grep -oE 'GLIBC_[0-9.]+' | sort -u
arm-linux-gnueabihf-nm -D libEn2Info.so | grep pluginAppInfo || true
