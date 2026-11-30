/* nofrendo のフォトフレーム向けの入口。2026-11-27。ROM のファイルを読み、nofrendo を動かす。
   使い方: nesemu <rom.nes>。終わるのはメニューのボタンを 2 秒押し続けたとき。 */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <nofrendo.h>

extern void osd_release(void);
extern long nl_sc(long n, long a, long b, long c, long d);
static char *rom_buffer;
static long rom_size;

char *osd_getromdata(void) { return rom_buffer; }

extern int t373_menu(const char *dir, const char *def, char *path, int pathn);
extern int nl_signal(int sig, void (*h)(int));
extern void _exit(int);
const char *t373_rom_path;
static char menu_path[512];    /* 2026-11-29: 置き場 + 「/」+ 名前(最大 255 バイト)が入る大きさにした */
/* 22:4x: 選ぶ画面の間に止める信号(nes_boot.sh が始め直すとき)が来たら、写真のアプリの画面を戻してから終わる。
   ゲームが始まると osd_init が同じ信号に osd_t373.c の処理を付け直す */
static void on_term_menu(int sig) { (void)sig; osd_release(); _exit(0); }

int main(int argc, char *argv[])
{
    if (argc < 2) { printf("使い方: %s <rom.nes> または %s -m <ROM の置き場> [初めに選んでおく名前]\n", argv[0], argv[0]); return 1; }
    /* 電源を入れたときに自動で動く(2026-11-27 23:43 本人)。動かなくなったときの逃げ道として、
       始まるときに「戻る」(ボタンの番号 11)を押していたら、何もしないで終わる */
    if ((((*(volatile const unsigned *)0x70401410u) >> 4) & 15) == 11) {
        printf("t373: 「戻る」が押されているので動かさない\n");
        return 2;
    }
    /* 2026-11-28: 塞がれた信号を外す(起動の台本から受け継いでいても SIGALRM が届くように)。
       12:2x: /proc/self/status を全部出す記録は外した(SIGALRM は届いていると確かめたため) */
    {
        unsigned long zero[4] = {0, 0, 0, 0}, old[4] = {0, 0, 0, 0};
        nl_sc(4195, 3, (long)zero, (long)old, 16);   /* rt_sigprocmask(SIG_SETMASK(MIPS は 3), 空, 前の値, 16) */
    }
    /* 2026-11-28 22:2x: -m なら、ゲームを選ぶ画面(menu_t373.c)を出し、選んだ ROM を置き場から直接読む。
       戻り値 3 = 写真に戻る(nes_boot.sh はこれで繰り返しをやめる) */
    const char *rom = argv[1];
    if (argv[1][0] == '-' && argv[1][1] == 'm' && argv[1][2] == 0) {
        if (argc < 3) { printf("t373: -m の後に置き場が無い\n"); return 1; }
        nl_signal(15, on_term_menu);    /* SIGTERM */
        int m = t373_menu(argv[2], argc >= 4 ? argv[3] : 0, menu_path, (int)sizeof(menu_path));
        if (m != 0) {
            osd_release();
            return m;
        }
        rom = menu_path;
    }
    t373_rom_path = rom;    /* 2026-11-29: 記録(dump_t373.c)を ROM と同じ置き場に書くため。記録の機能は 2026-11-30 に外し、今は使っていない */
    int fd = open(rom, O_RDONLY);
    if (fd < 0) { printf("t373: ROM が開けない %s\n", rom); osd_release(); return 1; }
    rom_size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    rom_buffer = malloc((size_t)rom_size + 16);
    if (!rom_buffer) { printf("t373: メモリが足りない\n"); return 1; }
    long got = 0;
    while (got < rom_size) {
        long r = read(fd, rom_buffer + got, (size_t)(rom_size - got));
        if (r <= 0) break;
        got += r;
    }
    close(fd);
    printf("t373: ROM %s %ld バイト(読めた %ld)\n", rom, rom_size, got);
    if (got != rom_size) { osd_release(); return 1; }
    int r = nofrendo_main(argc, argv);
    osd_release();
    printf("t373: 終わり %d\n", r);
    return 0;
}
