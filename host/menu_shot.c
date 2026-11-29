/* M1 でゲームを選ぶ画面を撮る(2026-11-29)。フォトフレームと同じ menu_t373.c の描く関数を呼び、
   OSD の面(1024x600、VYUY)を host_osd に描いてファイルに書く。PNG にするのは shots_tool.py osd。
   使い方: menu_shot <出力.bin> <選ぶ番号> <名前>… */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t host_osd[1024 * 600 / 2];
static uint32_t host_key = 0xf0;
#define OSD_BASE ((uintptr_t)host_osd)
#define REG_KEY ((uintptr_t)&host_key)
long nl_sc(long n, long a, long b, long c, long d) { (void)n; (void)a; (void)b; (void)c; (void)d; return -1; }
unsigned nl_ms(void) { return 0; }
void t373_osd_take(void) {}
void t373_pad_poll(void) {}
unsigned int t373_pad_bits(void) { return 0; }
#include "../t373/menu_t373.c"

int main(int argc, char *argv[])
{
    if (argc < 4) { fprintf(stderr, "使い方: %s <出力.bin> <選ぶ番号> <名前>…\n", argv[0]); return 1; }
    /* t373_menu の描く部分と同じ順(一覧は M1 では getdents64 が無いので引数で渡す) */
    ng = 0;
    for (int i = 3; i < argc && ng < MAXG; i++) names[ng++] = argv[i];
    c_bg = yuv(0, 0, 0);
    c_bar = yuv(0x20, 0x40, 0xC0);
    c_text = yuv(0xC0, 0xC0, 0xC0);
    c_sel = yuv(0xFF, 0xFF, 0xFF);
    c_title = yuv(0xFF, 0xD0, 0x00);
    c_hint = yuv(0x80, 0x80, 0x80);
    fill(0, 0, SCR_W, SCR_H, c_bg);
    text((SCR_W - 11 * CELL) / 2, 40, "SELECT GAME", c_title, c_bg);
    text((SCR_W - 17 * CELL) / 2, SCR_H - 60, "OK / A  =  START", c_hint, c_bg);
    int sel = atoi(argv[2]);
    int top = sel - VISIBLE + 1;
    if (top < 0) top = 0;
    draw(sel, top);
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 1;
    fwrite(host_osd, 1, sizeof(host_osd), f);
    fclose(f);
    return 0;
}
