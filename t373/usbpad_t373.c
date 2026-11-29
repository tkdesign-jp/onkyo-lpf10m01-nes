/*
 * USB のゲームパッドを usbfs の口(drivers/usb/core/devio.c、文字装置 189)で直接読む。2026-11-28。
 * カーネル 2.6.14 には HID のドライバーも入力装置の層も無い(re/kallsyms.txt の 5,261 行を全部読んで確認)。
 * 代わりに devio.c(usbdev_open・proc_submiturb・usbdev_ioctl)が入っているので、私のプログラムが
 * 割り込みの転送を出して HID のレポートを読む。/dev に節は無いので /tmp に mknod で作る。
 * 番号: minor = (バスの番号 - 1) * 128 + (機器の番号 - 1)。ルートハブが機器 1(minor 0)。
 * ioctl の番号は MIPS の形(読み 2・書き 4 が 29 ビット目から)。
 *
 * 18:4x 受け取りを常に 2 つ出しておくように直した(遊んでいる途中で効かなくなる件の根本の直し)。
 *   症状: 数分〜数時間で受け取りの転送が終わらなくなる(REAPURBNDELAY が -11 のまま。誤りも返らない)。抜き差しで戻る。
 *   原因(フレームのカーネルを逆コンパイルして確かめた。re/kernel_ehci1.c):
 *     ホストは EHCI の方式。ehci_work は割り込みの端点の転送が終わって待ち行列が空になると、すぐ intr_deschedule で
 *     周期のスケジュールから外し、周期の転送が 0 本になれば disable_periodic で周期のスケジュールごと止める。
 *     次に転送を出すと qh_schedule で付け直し、enable_periodic で動かし直す。受け取りを 1 つずつ出し直していた前の版では、
 *     レポートが 1 つ届くたびにこの「外す → 止める → 付け直す → 動かす」が回っていた。F310 は全速の機器なので
 *     高速の線の上では分割の転送になり、その途中で外すと詰まる(推測。押す回数が多いほど早く止まったのと合う)。
 *   先人: linux-usb 2013-06 Ming Lei と Alan Stern「[PATCH v3 3/4] USB: EHCI: improve interrupt qh unlink」。
 *     EHCI のドライバーは空になった割り込みの端点を外す。カーネルの中のドライバーは完了の処理の中で出し直すので
 *     ほとんど空にならないが、出し直しが遅れると毎回外される、と書いてある(前提はカーネル 3.10 前後)。
 *   直し方: 受け取りを 2 つ出しておく。1 つが返っても、もう 1 つが残るので待ち行列は空にならず、外す道を通らない。
 *   受け取りの大きさは端点の最大パケット(F310 は 32)のまま(2013-07 Rong Wang の件: 最大パケットより大きいと終わらない)。
 * 外したもの: LED の命令による見張り(F310 は返事をしない)と、10 秒届かなければ開き直す処理(本人「根本的に直して」)。
 * USBDEVFS_DISCARDURB(取り消し)は使わない。12:0x にこのドライバーで転送が壊れた。
 */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

typedef unsigned int u32;
typedef unsigned char u8;
extern long nl_sc(long n, long a, long b, long c, long d);
extern long nl_ioctl(int fd, unsigned long req, void *arg);
extern unsigned nl_ms(void);

#define USBDEVFS_SUBMITURB       0x402C550Au   /* _IOR('U', 10, struct usbdevfs_urb)。大きさ 44 */
#define USBDEVFS_REAPURBNDELAY   0x8004550Du   /* _IOW('U', 13, void *) */
#define USBDEVFS_CLAIMINTERFACE  0x4004550Fu   /* _IOR('U', 15, unsigned int) */
#define URB_TYPE_INTERRUPT       1
#define PAD_NURB                 2             /* 同時に出しておく受け取りの数 */

struct usbdevfs_urb {
    unsigned char type, endpoint;
    int status;
    unsigned int flags;
    void *buffer;
    int buffer_length, actual_length, start_frame, number_of_packets, error_count;
    unsigned int signr;
    void *usercontext;
};

static int pad_fd = -1;
static u32 pad_last_try;
static int pad_ep, pad_maxp, pad_ifnum;
static struct usbdevfs_urb pad_urb[PAD_NURB];
static u8 pad_rep[PAD_NURB][64];
static int pad_busy[PAD_NURB];           /* その受け取りが出ている */
static u8 pad_prev[64];
static int pad_prev_len = -1, pad_prints;
static u32 pad_stat_ms, n_in;

/* t373_pad_report: 最後に読めたレポート(ボタンの割り当てを作るときに使う) */
u8 t373_pad_last[64];
int t373_pad_last_len;

static void hexline(const char *title, const u8 *b, int n)
{
    printf("t373: パッド %s(%d バイト):", title, n);
    for (int i = 0; i < n; i++) printf(" %02x", b[i]);
    printf("\n");
}

static int pad_submit(int k)
{
    memset(&pad_urb[k], 0, sizeof(pad_urb[k]));
    pad_urb[k].type = URB_TYPE_INTERRUPT;
    pad_urb[k].endpoint = (unsigned char)pad_ep;
    pad_urb[k].buffer = pad_rep[k];
    pad_urb[k].buffer_length = pad_maxp;
    long r = nl_ioctl(pad_fd, USBDEVFS_SUBMITURB, &pad_urb[k]);
    if (r < 0) {
        printf("t373: パッド 転送 %d を出せない 戻り %ld\n", k, r);
        return -1;
    }
    pad_busy[k] = 1;
    return 0;
}

static void pad_close(const char *why)
{
    printf("t373: パッド 閉じる(%s)受け取り %u\n", why, n_in);
    if (pad_fd >= 0) close(pad_fd);
    pad_fd = -1;
    for (int k = 0; k < PAD_NURB; k++) pad_busy[k] = 0;
    pad_prev_len = -1;
    pad_prints = 0;
    n_in = 0;
    t373_pad_last_len = 0;     /* 抜かれたら押しっぱなしにならないように */
}

/* 開いた機器の記述子を読み、HID の割り込みの IN 端点を探す。見つかれば 1 */
static int pad_try(int fd, int minor)
{
    static u8 d[512];
    long n = read(fd, d, sizeof(d));
    if (n < 18) { printf("t373: パッド minor %d 記述子が読めない 戻り %ld\n", minor, n); return 0; }
    int vid = d[8] | (d[9] << 8), pid = d[10] | (d[11] << 8);
    /* ハブ(ルートハブ)は黙って飛ばす */
    if (d[4] == 9) return 0;
    printf("t373: パッド minor %d 機器 VID %04x PID %04x\n", minor, vid, pid);
    int i = 18, cur_if = -1, cur_cls = -1, ep = -1, maxp = 0, ifn = -1;
    while (i + 2 <= n) {
        int len = d[i], typ = d[i + 1];
        if (len < 2 || i + len > n) break;
        if (typ == 4 && len >= 9) { cur_if = d[i + 2]; cur_cls = d[i + 5]; }
        if (typ == 5 && len >= 7) {
            int a = d[i + 2], at = d[i + 3] & 3, mp = d[i + 4] | (d[i + 5] << 8);
            if (ep < 0 && (a & 0x80) && at == 3 && (cur_cls == 3 || cur_cls == 0xff)) { ep = a; maxp = mp; ifn = cur_if; }
        }
        i += len;
    }
    if (ep < 0) { printf("t373: パッド minor %d に割り込みの IN 端点が無い\n", minor); return 0; }
    if (maxp > 64) maxp = 64;
    if (maxp <= 0) maxp = 8;
    unsigned int v = (unsigned int)ifn;
    long r = nl_ioctl(fd, USBDEVFS_CLAIMINTERFACE, &v);
    printf("t373: パッド 口 %d を取る 戻り %ld、端点 %02x 大きさ %d、受け取りを %d つ出す\n", ifn, r, ep, maxp, PAD_NURB);
    pad_fd = fd; pad_ep = ep; pad_maxp = maxp; pad_ifnum = ifn;
    pad_stat_ms = nl_ms();
    for (int k = 0; k < PAD_NURB; k++)
        if (pad_submit(k) < 0) { pad_close("転送を出せない"); return 1; }
    return 1;
}

/* 11:1x: 本人のコントローラーはロジクールの Chillstream(G-UH21)。VID 046d PID c242、口の種類 ff 5d 01 = XInput(Xbox 360 と同じ)。
   レポート 20 バイト: [2] bit0 上 1 下 2 左 3 右 4 START 5 BACK、[3] bit0 LB 1 RB 2 ガイド 4 A 5 B 6 X 7 Y、
   [6..7] 左スティック X、[8..9] 左スティック Y(上が正。符号つき 16 ビット)。十字キーと A・B・X・Y は記録で確かめた。
   NES のビット: 0 A、1 B、2 SELECT、3 START、4 上、5 下、6 左、7 右 */
u32 t373_pad_bits(void)
{
    if (pad_fd < 0 || t373_pad_last_len < 14) return 0;
    const u8 *r = t373_pad_last;
    u32 b = 0;
    if (r[2] & 0x01) b |= 1u << 4;
    if (r[2] & 0x02) b |= 1u << 5;
    if (r[2] & 0x04) b |= 1u << 6;
    if (r[2] & 0x08) b |= 1u << 7;
    if (r[2] & 0x10) b |= 1u << 3;
    if (r[2] & 0x20) b |= 1u << 2;
    /* 11:4x 本人: Q*bert の操作の設定画面(A = YES、B = NO)で、Xbox の A を押すと NO になって設定がずれた。
       文字を合わせる: Xbox A → NES A、Xbox B → NES B。X と Y は使わない */
    if (r[3] & 0x10) b |= 1u << 0;    /* Xbox A → NES A */
    if (r[3] & 0x20) b |= 1u << 1;    /* Xbox B → NES B */
    int lx = (short)(r[6] | (r[7] << 8)), ly = (short)(r[8] | (r[9] << 8));
    if (lx < -16000) b |= 1u << 6;
    if (lx > 16000) b |= 1u << 7;
    if (ly > 16000) b |= 1u << 4;
    if (ly < -16000) b |= 1u << 5;
    return b;
}

/* 受け取りの転送 k が終わった。中身を写して、すぐ同じ k を出し直す(もう 1 つは出たまま) */
static void pad_in_done(int k)
{
    struct usbdevfs_urb *u = &pad_urb[k];
    pad_busy[k] = 0;
    if (u->status == 0 && u->actual_length > 0) {
        int len = u->actual_length;
        const u8 *rep = pad_rep[k];
        n_in++;
        if (rep[0] == 0x00 && len >= 14) {
            /* 入力のレポート(00 14 ...)。入力以外(01 03 xx など)はボタンの状態に使わない */
            memcpy(t373_pad_last, rep, (size_t)len);
            t373_pad_last_len = len;
            if (len != pad_prev_len || memcmp(pad_prev, rep, (size_t)len) != 0) {
                if (pad_prints < 1) { pad_prints++; hexline("最初のレポート", rep, len); }
                memcpy(pad_prev, rep, (size_t)len);
                pad_prev_len = len;
            }
        }
    } else if (u->status != 0) {
        printf("t373: パッド 転送 %d の結果 %d\n", k, u->status);
        if (u->status == -19 || u->status == -108) { pad_close("抜かれた"); return; }
    }
    if (pad_submit(k) < 0) pad_close("出し直せない");
}

/* osd_getinput から毎コマ呼ぶ */
void t373_pad_poll(void)
{
    if (pad_fd < 0) {
        u32 now = nl_ms();
        if (now - pad_last_try < 1000u) return;
        pad_last_try = now;
        for (int minor = 0; minor < 16; minor++) {
            char path[24];
            snprintf(path, sizeof(path), "/tmp/usbdev%d", minor);
            nl_sc(4014, (long)path, 0020000 | 0600, (189 << 8) | minor, 0);   /* mknod。すでにあれば失敗してよい */
            int fd = open(path, O_RDWR);
            if (fd < 0) continue;
            if (pad_try(fd, minor)) { if (pad_fd >= 0) return; }
            else close(fd);
        }
        return;
    }
    /* 終わった転送を全部受け取る(1 コマに 2 つ返ることもある) */
    for (int loop = 0; loop < 2 * PAD_NURB && pad_fd >= 0; loop++) {
        void *p = 0;
        long r = nl_ioctl(pad_fd, USBDEVFS_REAPURBNDELAY, &p);
        if (r == -11) break;                         /* EAGAIN: 終わった転送は無い */
        if (r < 0) { char w[40]; snprintf(w, sizeof(w), "受け取りの戻り %ld", r); pad_close(w); return; }
        int k = -1;
        for (int j = 0; j < PAD_NURB; j++) if (p == &pad_urb[j]) k = j;
        if (k < 0) { printf("t373: パッド 知らない転送が返った %p\n", p); continue; }
        pad_in_done(k);
    }
    if (pad_fd < 0) return;
    u32 now = nl_ms();
    if (now - pad_stat_ms >= 60000u) {
        pad_stat_ms = now;
        int busy = 0;
        for (int j = 0; j < PAD_NURB; j++) busy += pad_busy[j];
        printf("t373: パッド 60 秒 受け取り %u 出ている転送 %d\n", n_in, busy);
    }
}
