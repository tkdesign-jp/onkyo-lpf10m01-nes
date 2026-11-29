#!/bin/sh
# nofrendo をフォトフレーム(MIPS32、libc なし)向けに作る。2026-11-27。M1 で動かす。
set -u
cd "$(dirname "$0")"
S=../third_party/nofrendo_nesemu_linux
INC="-I$S/core -I$S/core/cpu -I$S/core/libsnss -I$S/core/mappers -I$S/core/nes -I$S/core/sndhrdw"
CF="-target mipsel-linux-musleabi -mcpu=mips32r2 -O3 -fno-pic -mno-abicalls -G0 -fno-stack-protector -ffunction-sections -fdata-sections -DNO_MEM_DEBUG -w -Wno-error=implicit-function-declaration -Wno-error=int-conversion -Wno-error=incompatible-pointer-types -include stdlib.h -include string.h -include stdio.h"
rm -rf obj && mkdir -p obj
n=0
for f in $(find $S/core -name '*.c' ! -name memguard.c ! -name nes.c ! -name vid_drv.c ! -name nes6502.c ! -name nes_apu.c ! -name nes_ppu.c | sort) nes_t373.c nes_ppu_t373.c vid_drv_t373.c nes6502_t373.c nes_apu_t373.c nlibc.c osd_t373.c usbpad_t373.c menu_t373.c main_t373.c; do
    o=obj/$(echo $f | tr '/.' '__').o
    zig cc $CF $INC -c $f -o $o 2>> obj/cc.log || { echo "コンパイル失敗 $f"; exit 1; }
    n=$((n + 1))
done
echo "コンパイル $n 本"
zig cc -target mipsel-linux-musleabi -mcpu=mips32r2 -static -nodefaultlibs -fno-pic -mno-abicalls -Wl,-e,rd_start -Wl,--gc-sections -s -o nesemu obj/*.o > obj/ld.log 2>&1
echo "リンク rc=$?"
ls -l nesemu 2>/dev/null && shasum -a 256 nesemu
