#!/bin/sh
# M1 でゲームの画面を撮る版(host_shot.c)を組む。2026-11-29。中身はフォトフレームと同じ nes_t373.c・nes_ppu_t373.c など。
# 使い方: sh build_host_shot.sh → ./nesemu_shot <rom.nes> <秒> <出力の頭> <撮るコマ,…> [START,…] [A,…]
set -u
cd "$(dirname "$0")"
S=../third_party/nofrendo_nesemu_linux
INC="-I$S/core -I$S/core/cpu -I$S/core/libsnss -I$S/core/mappers -I$S/core/nes -I$S/core/sndhrdw"
rm -rf obj_shot && mkdir -p obj_shot
for f in $(find $S/core -name '*.c' ! -name memguard.c ! -name nes.c ! -name bitmap.c ! -name vid_drv.c ! -name nes6502.c ! -name nes_apu.c ! -name nes_ppu.c | sort) ../t373/nes_t373.c ../t373/vid_drv_t373.c ../t373/nes6502_t373.c ../t373/nes_apu_t373.c ../t373/nes_ppu_t373.c host_shot.c bitmap_host.c; do
    clang -O2 -w -fsigned-char -DNO_MEM_DEBUG -include stdint.h -include stdlib.h -include string.h -include stdio.h $INC -c $f -o obj_shot/$(echo $f | tr '/.' '__').o 2>> obj_shot/cc.log || { echo "失敗 $f"; exit 1; }
done
clang -o nesemu_shot obj_shot/*.o > obj_shot/ld.log 2>&1
echo "リンク rc=$?"
ls -l nesemu_shot
