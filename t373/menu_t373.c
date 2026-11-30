/*
 * 電源を入れたときにゲームを選ぶ画面(2026-11-28 22:2x 本人「電源を入れた時にゲームセレクトを入れて」)。
 * nesemu -m <ROM の置き場> <初めに選んでおく名前> で動く(main_t373.c)。
 *  - 置き場の *.nes を名前の順に並べ、最後に「BACK TO PHOTOS」(写真に戻る)を置く
 *  - 十字キーの上下(本体のボタン・USB のコントローラー)で選び、決定・A・START で始める
 *  - 文字は nofrendo の 6x6 の字形(gui_elem.c の small。英大文字・数字・記号だけ)を 6 倍にして描く
 *  - 画面は osd_t373.c と同じ OSD の面(0x60500000、1024x600、VYUY)。始める前に t373_osd_take で面を写しておき、
 *    写真に戻るときは osd_release で元に戻す
 * 戻り値: 0 = 選んだ(path に ROM のファイル名)、3 = 写真に戻る、1 = 一覧が作れない
 */
#include <string.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <noftypes.h>
#include <gui_elem.h>

typedef unsigned int u32;
typedef unsigned char u8;
extern long nl_sc(long n, long a, long b, long c, long d);
extern unsigned nl_ms(void);
extern int usleep(unsigned us);
extern void t373_osd_take(void);
extern void t373_pad_poll(void);
extern u32 t373_pad_bits(void);

/* 2026-11-29: M1 で画面を撮るため(host/menu_shot.c)に、外から差し替えられるようにした。フォトフレーム向けは同じ値 */
#ifndef OSD_BASE
#define OSD_BASE 0x60500000u
#endif
#define SCR_W    1024
#define SCR_H    600
#ifndef REG_KEY
#define REG_KEY  0x70401410u
#endif

static volatile u32 *mrow(int y) { return (volatile u32 *)(OSD_BASE + (u32)y * SCR_W * 2); }

/* RGB → VYUY の 1 語(osd_t373.c の set_palette と同じ式) */
static u32 yuv(int r, int g, int b)
{
    int y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
    int u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
    int v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
    return (u32)v | ((u32)y << 8) | ((u32)u << 16) | ((u32)y << 24);
}

/* x と w は画素(偶数)。1 語 = 2 画素 */
static void fill(int x, int y, int w, int h, u32 c)
{
    for (int j = 0; j < h; j++) {
        if (y + j < 0 || y + j >= SCR_H) continue;
        volatile u32 *r = mrow(y + j) + x / 2;
        for (int i = 0; i < w / 2; i++) r[i] = c;
    }
}

/* 1 字 = 6x6 の字形を、横 6 画素(3 語)・縦 6 行に広げる。1 字の幅は 36 画素 */
#define CELL 36
static void text(int x, int y, const char *s, u32 fg, u32 bg)
{
    for (; *s; s++, x += CELL) {
        int code = (unsigned char)*s;
        if (code < 32 || code > 0x7F) code = 0x7F;
        const u8 *ln = small.character[code - 32].lines;
        for (int fy = 0; fy < 6; fy++)
            for (int fx = 0; fx < 6; fx++) {
                int on = fx < 5 && (ln[fy] & (0x80 >> fx));
                fill(x + fx * 6, y + fy * 6, 6, 6, on ? fg : bg);
            }
    }
}

/* ---- ROM の一覧(getdents64。MIPS o32 は 4219) ---- */
/* 2026-11-29 08:0x 本人「1 と 2 を直して」: 前は 1 本 64 バイト未満・48 本までで、超えた分は黙って飛ばしていた。
   名前は 1 つの置き場(pool)に詰めて入れ、長さの制限は Linux の名前の上限(255 バイト)だけにする。本数は 2000 本まで。
   それでも入りきらないときは、飛ばした本数を記録に出す */
#define MAXG  2000
#define POOLN (256 * 1024)
static char pool[POOLN];
static char *names[MAXG];
static int ng, nskip;
static int is_nes(const char *n)
{
    size_t l = strlen(n);
    /* 「.」で始まる名前は飛ばす(Mac が作る ._xxx.nes。22:28 にカードに ._rom.txt があった) */
    return n[0] != '.' && l > 4 && strcasecmp(n + l - 4, ".nes") == 0;
}
/* 2026-11-29 10:4x 本人「ロムを抜いたものがメニューに残る。これも消すようにして」(本人の選択「2-2」):
   消したはずの ROM が一覧に出た(M1 で消したカードを挿し直した後。電源の入れ直しで消えた。フレームが前の目次を覚えていたと見ている。推測)。
   並べる前に、実際に開けて頭の 4 バイトが iNES の印「NES」+ 0x1A のものだけを並べる。開けない・印が無いものは数えて記録に出す */
static int nbad;
static int rom_ok(const char *dir, const char *name)
{
    static char p[600];
    size_t dl = strlen(dir), nl = strlen(name);
    if (dl + 1 + nl + 1 > sizeof(p)) return 0;
    memcpy(p, dir, dl);
    p[dl] = '/';
    memcpy(p + dl + 1, name, nl + 1);
    int fd = open(p, O_RDONLY, 0);
    if (fd < 0) return 0;
    unsigned char h[4] = {0, 0, 0, 0};
    long r = read(fd, h, 4);
    close(fd);
    return r == 4 && h[0] == 'N' && h[1] == 'E' && h[2] == 'S' && h[3] == 0x1A;
}
static int list_dir(const char *dir)
{
    static long long buf[512];    /* 4096 バイト、8 の倍数の番地 */
    int fd = open(dir, O_RDONLY, 0);
    if (fd < 0) { printf("t373: 選ぶ画面 置き場 %s を開けない\n", dir); return -1; }
    ng = 0; nskip = 0; nbad = 0;
    size_t used = 0;
    for (;;) {
        long n = nl_sc(4219, fd, (long)buf, (long)sizeof(buf), 0);
        if (n <= 0) break;
        for (long off = 0; off < n;) {
            const u8 *e = (const u8 *)buf + off;
            unsigned reclen = (unsigned)(e[16] | (e[17] << 8));
            const char *nm = (const char *)e + 19;
            if (reclen == 0) break;
            if (is_nes(nm) && !rom_ok(dir, nm)) {
                nbad++;
                printf("t373: 選ぶ画面 開けないか ROM でないので並べない %s\n", nm);
            } else if (is_nes(nm)) {
                size_t l = strlen(nm) + 1;
                if (ng < MAXG && used + l <= POOLN) {
                    names[ng] = pool + used;
                    memcpy(names[ng], nm, l);
                    used += l;
                    ng++;
                } else nskip++;
            }
            off += reclen;
        }
    }
    close(fd);
    if (nskip) printf("t373: 選ぶ画面 入りきらずに飛ばした ROM %d 本(上限 %d 本・名前の合計 %d バイト)\n", nskip, MAXG, POOLN);
    /* 名前の順(大文字小文字を区別しない)。入れ替えるのは指す先だけ */
    for (int i = 1; i < ng; i++)
        for (int j = i; j > 0 && strcasecmp(names[j - 1], names[j]) > 0; j--) {
            char *t = names[j]; names[j] = names[j - 1]; names[j - 1] = t;
        }
    return ng;
}

/* 画面に出す名前: 拡張子を外して大文字にする。長すぎたら切る(1 行 22 字) */
static void shown(char *o, const char *n)
{
    size_t l = strlen(n) - 4;
    if (l > 22) l = 22;
    for (size_t i = 0; i < l; i++) o[i] = (n[i] >= 'a' && n[i] <= 'z') ? n[i] - 32 : n[i];
    o[l] = 0;
}

#define LIST_X   136
#define LIST_Y   120
#define LINE_H   44
#define VISIBLE  9
static u32 c_bg, c_bar, c_text, c_sel, c_title, c_hint;
static void draw(int sel, int top)
{
    int items = ng + 1;
    fill(0, LIST_Y - 6, SCR_W, VISIBLE * LINE_H + 12, c_bg);
    for (int k = 0; k < VISIBLE && top + k < items; k++) {
        int i = top + k, y = LIST_Y + k * LINE_H;
        char s[32];
        if (i < ng) shown(s, names[i]); else strcpy(s, "BACK TO PHOTOS");
        u32 bg = (i == sel) ? c_bar : c_bg;
        if (i == sel) fill(LIST_X - 24, y - 4, SCR_W - 2 * (LIST_X - 24), LINE_H, c_bar);
        text(LIST_X, y, s, (i == sel) ? c_sel : c_text, bg);
    }
    /* 上下にまだあるときの印 */
    fill(SCR_W - 80, LIST_Y, 36, 36, c_bg);
    fill(SCR_W - 80, LIST_Y + (VISIBLE - 1) * LINE_H, 36, 36, c_bg);
    if (top > 0) text(SCR_W - 80, LIST_Y, "^", c_hint, c_bg);
    if (top + VISIBLE < items) text(SCR_W - 80, LIST_Y + (VISIBLE - 1) * LINE_H, "V", c_hint, c_bg);
}

int t373_menu(const char *dir, const char *def, char *path, int pathn)
{
    c_bg = yuv(0, 0, 0);
    c_bar = yuv(0x20, 0x40, 0xC0);
    c_text = yuv(0xC0, 0xC0, 0xC0);
    c_sel = yuv(0xFF, 0xFF, 0xFF);
    c_title = yuv(0xFF, 0xD0, 0x00);
    c_hint = yuv(0x80, 0x80, 0x80);
    if (list_dir(dir) < 0) return 1;
    printf("t373: 選ぶ画面 ROM %d 本(置き場 %s、初めの選択 %s、開けないか ROM でないので並べなかった %d 本)\n", ng, dir, def ? def : "-", nbad);
    t373_osd_take();
    fill(0, 0, SCR_W, SCR_H, c_bg);
    text((SCR_W - 11 * CELL) / 2, 40, "SELECT GAME", c_title, c_bg);
    text((SCR_W - 17 * CELL) / 2, SCR_H - 60, "OK / A  =  START", c_hint, c_bg);

    int sel = 0, items = ng + 1;
    if (def)
        for (int i = 0; i < ng; i++)
            if (strcasecmp(names[i], def) == 0) sel = i;
    int top = sel - VISIBLE + 1;
    if (top < 0) top = 0;
    draw(sel, top);

    /* ボタンが全部離れるまで受け付けない(ゲームを終えたメニューの長押しが残っているため) */
    int armed = 0, last = 0;
    u32 held_since = 0, next_rep = 0;
    /* 22:3x: 1 回目は本体のボタンもコントローラーも効かなかった(本人)。何も押していないときの値が 0 とは限らないので、
       知っているボタン(1 2 3 5 7 9 11)が押されていなければ受け付け始める。調べるために、値が変わるたびと 10 秒ごとに記録に出す */
    int last_k = -1;
    u32 last_pb = 0xffffffffu, loops = 0, beat = nl_ms();
    for (;;) {
        usleep(15000);
        loops++;
        t373_pad_poll();
        int k = (int)((*(volatile const u32 *)REG_KEY >> 4) & 15);
        u32 pb = t373_pad_bits();
        if (k != last_k || pb != last_pb) {
            printf("t373: 選ぶ画面 本体のボタン %d コントローラー %x(受け付け %d)\n", k, pb, armed);
            last_k = k; last_pb = pb;
        }
        if (nl_ms() - beat >= 10000u) {
            beat = nl_ms();
            printf("t373: 選ぶ画面 待っている(繰り返し %u 回、選択 %d)\n", loops, sel);
        }
        int known = (k == 1 || k == 2 || k == 3 || k == 5 || k == 7 || k == 9 || k == 11);
        int up = (k == 7) || (pb & (1u << 4));
        int down = (k == 9) || (pb & (1u << 5));
        int ok = (k == 5) || (k == 1) || (pb & 1u) || (pb & (1u << 3));
        int now_btn = up ? 1 : down ? 2 : ok ? 3 : 0;
        if (!armed) { if (!known && pb == 0) armed = 1; continue; }
        u32 t = nl_ms();
        int move = 0;
        if (now_btn != last) {
            last = now_btn;
            held_since = t;
            next_rep = t + 400;
            if (now_btn == 1) move = -1;
            else if (now_btn == 2) move = 1;
            else if (now_btn == 3) break;
        } else if ((now_btn == 1 || now_btn == 2) && (int)(t - next_rep) >= 0) {
            next_rep = t + 120;
            move = (now_btn == 1) ? -1 : 1;
        }
        (void)held_since;
        if (move) {
            sel = (sel + move + items) % items;
            if (sel < top) top = sel;
            if (sel >= top + VISIBLE) top = sel - VISIBLE + 1;
            draw(sel, top);
        }
    }
    /* 始める前に面を黒にする(ゲームの絵は真ん中の 768 画素にしか書かないので、左右に字が残らないように) */
    fill(0, 0, SCR_W, SCR_H, c_bg);
    if (sel >= ng) { printf("t373: 選ぶ画面 写真に戻る\n"); return 3; }
    snprintf(path, (size_t)pathn, "%s/%s", dir, names[sel]);
    printf("t373: 選ぶ画面 %s を選んだ\n", names[sel]);
    /* 選んだ名前を nes_boot.sh に渡す(次に選ぶ画面を出すときの初めの選択と、rom.txt に書き戻すため) */
    int fd = open("/tmp/nesboot/chosen.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { write(fd, names[sel], strlen(names[sel])); close(fd); }
    return 0;
}
