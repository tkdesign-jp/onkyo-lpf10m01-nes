/*
 * nofrendo のフォトフレーム(ONKYO LPF10M01、T373AT)向けの部分。2026-11-27。
 * 元: nofrendo_nesemu_linux の platform/osd_linux.c・fb.c・input.c・osd.c(スレッドと /dev/fb0・evdev・ALSA を使う形)。
 * ここでは libc なし(nlibc.c)で、スレッドを使わない:
 *  - 時間の刻み: setitimer + SIGALRM で 60 回/秒、nofrendo の timer_isr(回数を足すだけ)を呼ぶ
 *  - 画面: OSD の面(ユーザーの番地 0x60500000、1024x600、VYUY = V | Y0<<8 | U<<16 | Y1<<24)に 2 倍で描く(512x480 を中央)
 *          表示の入り切りは 0x70401cf0(描く間は元の値 | 0x86。repmenu と同じ)。始めに面の全部を写し、終わるときに戻す
 *  - 入力: 本体のボタン 0x70401410 の bit7〜4(1 度に 1 つしか読めない)。メニュー 1、左 2、右 3、決定 5、上 7、下 9、戻る 11
 *          左右上下 → 十字、決定 → A、戻る → B、メニュー(短く)→ START、メニューを 2 秒押し続ける → 終わる
 *  - 音: まだ出さない(nofrendo の音の処理は呼ばない)
 */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <signal.h>
#include <errno.h>
#include <sys/time.h>
#include <noftypes.h>
#include <bitmap.h>
#include <nofconfig.h>
#include <event.h>
#include <gui.h>
#include <log.h>
#include <nes.h>
#include <nes_pal.h>
#include <nesinput.h>
#include <osd.h>
#include <nofrendo.h>
#include <nes6502.h>

typedef unsigned int u32;
typedef unsigned char u8;
extern int nl_signal(int sig, void (*h)(int));
extern size_t nl_heap_used(void);

#define OSD_BASE  0x60500000u
#define SCR_W     1024
#define SCR_H     600
#define REG_OSD   0x70401cf0u
#define REG_KEY   0x70401410u
#define OSD_SHOW  0x86u
#define NES_W     256
/* 2026-11-27 23:35 本人「もう少し大きく。上下に余白がある」: 横 3 倍(768)・縦は 600 行いっぱい(240 行なら 2.5 倍) */
#define OUT_W     (NES_W * 3)                  /* 768 画素 */
#define OUT_WW    (OUT_W / 2)                  /* 1 行の語数 384 */
#define DST_X     ((SCR_W - OUT_W) / 2)        /* 128 */

static u32 saved_reg;
static u32 *saved_osd;
static int osd_taken;

static volatile u32 *row(int y) { return (volatile u32 *)(OSD_BASE + (u32)y * SCR_W * 2); }

/* ---- 時間の刻み ---- */
static void (*timer_func)(void);
static volatile u32 alarm_count;
static u32 frames_drawn;
static volatile int hard_quit;      /* 止める信号か、メニューの 3 秒の長押し(タイマーの中で見る) */
static volatile u32 stage_cnt[16];  /* 段階ごとの、割り込みが当たった回数(nes_t373.c の ST_*) */
static u32 alarm_menu_count;
void osd_release(void);
extern void _exit(int);
static void emergency_exit(const char *why)
{
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    setitimer(ITIMER_REAL, &it, 0);
    printf("t373: %s。OSD を戻して終わる\n", why);
    osd_release();
    _exit(0);
}
static void on_alarm(int sig)
{
    (void)sig;
    alarm_count++;
    if (timer_func) timer_func();
    /* エミュレーションが遅れて入力の処理が回らないときも終われるように、メニューの 3 秒(180 回)の長押しをここで見る */
    if ((((*(volatile const u32 *)REG_KEY) >> 4) & 15) == 1) {
        if (++alarm_menu_count >= 180) emergency_exit("メニューの 3 秒の長押し");
    } else {
        alarm_menu_count = 0;
    }
    if (hard_quit) emergency_exit("止める信号");
    /* 2026-11-28 20:1x: 時間の内訳。割り込みのたびに、今どの段階にいるかを数える(60 秒ごとの行で出す) */
    {
        extern volatile int t373_stage;
        int s = t373_stage;
        if (s >= 0 && s < 16) stage_cnt[s]++;
    }
}

int osd_installtimer(int frequency, void *func, int funcsize, void *counter, int countersize)
{
    struct itimerval it;
    (void)funcsize; (void)counter; (void)countersize;
    timer_func = (void (*)(void))func;
    nl_signal(SIGALRM, on_alarm);
    it.it_interval.tv_sec = 0;
    it.it_interval.tv_usec = 1000000 / frequency;
    it.it_value = it.it_interval;
    setitimer(ITIMER_REAL, &it, 0);
    printf("t373: timer %d Hz\n", frequency);
    return 0;
}

/* ---- 音(2026-11-28 から。/dev/dsp = OSS、文字装置 14・1。取り出した rootfs の一覧で確認) ----
   待たずに書ける形で開き、1 コマ計算するごとに 周波数÷60 サンプルを作って書く。書けない分は捨てる(画面を優先)。
   ioctl の番号は MIPS の形(方向 3 ビットが 29 ビット目から、読み 2・書き 4) */
#include <fcntl.h>
#include <unistd.h>
extern long nl_ioctl(int fd, unsigned long req, void *arg);
extern unsigned nl_ms(void);
#define DSP_SPEED     0xC0045002u
#define DSP_SETFMT     0xC0045005u
#define DSP_CHANNELS   0xC0045006u
#define DSP_SETFRAG    0xC004500Au
#define DSP_GETOSPACE  0x4010500Cu
#define MIX_READ_VOL   0x40044D00u
static void (*sound_play)(void *buffer, int length);
static int dsp_fd = -1, dsp_rate = 22050, dsp_ch = 1;
static short abuf[512], sbuf[1024];
static u32 a_frac, a_written, a_dropped;
static int a_peak;      /* 5 秒ごとの、ゲームの音の振れ幅の最大(0 なら無音) */
static u32 a_skipped;   /* 5 秒ごとの、書き込みを断られたコマの数 */
#define A_FIFO 16384
static unsigned char a_fifo[A_FIFO];
static int a_fill, a_fill_max;   /* 取っておいた量と、5 秒ごとのその最大 */
static void audio_open(void)
{
    int v, info[4] = {0, 0, 0, 0};
    long r;
    int fd = open("/dev/dsp", O_WRONLY | O_NONBLOCK);
    printf("t373: 音 /dev/dsp を開いた %d\n", fd);
    if (fd < 0) return;
    v = (4 << 16) | 11;            /* 2048 バイト × 4 */
    r = nl_ioctl(fd, DSP_SETFRAG, &v); printf("t373: 音 SETFRAGMENT 戻り %ld 値 %x\n", r, v);
    /* 09:5x: last_app の audec_set_output_device と同じ順にする: RESET → SETFMT → STEREO(0 = 1 チャンネル) → SPEED */
    r = nl_ioctl(fd, 0x20005000u, 0); printf("t373: 音 RESET 戻り %ld\n", r);
    v = 0x10;                      /* AFMT_S16_LE */
    r = nl_ioctl(fd, DSP_SETFMT, &v); printf("t373: 音 SETFMT 戻り %ld 値 %x\n", r, v);
    v = 0;
    r = nl_ioctl(fd, 0xC0045003u, &v); printf("t373: 音 STEREO 戻り %ld 値 %d\n", r, v);
    if (r >= 0 && (v == 0 || v == 1)) dsp_ch = v + 1;
    /* 10:32 本人「音が割れてる・細切れ」。22050 Hz で作ると、装置は 1 秒 22,080 バイト(= 11025 サンプル)しか受け取らず、
       半分を捨てていた。装置は 22050 を受けたと返すが、実際は 11025 Hz で鳴らしていると推測(last_app も 11024 → 11025 に直す)。
       作る量を受け取る量に合わせるため 11025 Hz にする */
    /* 10:38 訂正: 22050 Hz のとき書けたのは 5 秒ごとに必ず 110,400 バイト = 1 コマ分(735 バイト)の 150 回。
       受け取る量が足りないのではなく、書き込みが 1 回おきに断られていた(待たずに書く形のため)。
       11025 Hz にしたら 4〜6 割を捨てた。22050 Hz に戻し、断られた分はプログラムの中に取っておいて次のコマで書く */
    v = 22050;
    r = nl_ioctl(fd, DSP_SPEED, &v); printf("t373: 音 SPEED 戻り %ld 値 %d\n", r, v);
    if (r >= 0 && v >= 8000 && v <= 48000) dsp_rate = v;
    r = nl_ioctl(fd, DSP_GETOSPACE, info);
    printf("t373: 音 GETOSPACE 戻り %ld 断片 %d 総数 %d 大きさ %d 空き %d バイト\n", r, info[0], info[1], info[2], info[3]);
    /* 2026-11-28 07:4x: 1 回目は音が出なかった(本人)。写真のアプリ(last_app)の機械語を読み、/dev/dsp に次の 3 つを
       渡していたので、同じことをする。0x80045025 = ライン入力の切り替え(関数 select_linein_on_off。0 = 切る)、
       0x80045020 = 音量(0〜100 | 0x6400)、0x80045010 = SETTRIGGER(2 = 出力を始める)
       09:5x: それでも聞こえなかった(本人「3」)。last_app の mute_off・audio_shutdown_enable は GPIO のレジスタに直接書く。
       写真のアプリが止めたままのアンプを、同じ書き込みで動かす(書く前と後の値を記録に出す) */
    /* 10:2x: サブエージェント(Claude)の解析と私の読み直し: 音が鳴る組み合わせは audio_shutdown_disenable(1560=0xff、1550=0x81。
       ライン入力を入れるときと HDMI から戻るときに呼ぶ)+ mute_off。さらに mute_on は set_volume_0 で音量のレジスタ 0x70400e90 を
       0xff(表 20 30 40 50 60 80 a8 ff の最後 = 無音)にする。写真の表示中は誰も戻さない。私はこれまで e90 を書いていなかった */
    volatile u8 *g60 = (volatile u8 *)0x70401560u, *g50 = (volatile u8 *)0x70401550u;
    volatile u32 *g30 = (volatile u32 *)0x70401530u, *g20 = (volatile u32 *)0x70401520u;
    volatile u32 *e80 = (volatile u32 *)0x70400e80u, *e90 = (volatile u32 *)0x70400e90u;
    printf("t373: 音 前 1520=%x 1530=%x 1550=%x 1560=%x e80=%x e90=%x\n", *g20, *g30, *g50, *g60, *e80, *e90);
    /* audio_shutdown_disenable と同じ: 1560 に 0xff、1550 に 0x81(1 バイト) */
    *g60 = 0xff;
    *g50 = 0x81;
    v = 0;
    r = nl_ioctl(fd, 0x80045025u, &v); printf("t373: 音 ライン入力(0x80045025)に 0 戻り %ld\n", r);
    v = 0x6464;                    /* 下位 = 左、上位 = 右、0〜100(audio_system_volume) */
    r = nl_ioctl(fd, 0x80045020u, &v); printf("t373: 音 音量(0x80045020)に %x 戻り %ld\n", v, r);
    v = 2;
    r = nl_ioctl(fd, 0x80045010u, &v); printf("t373: 音 SETTRIGGER に 2 戻り %ld\n", r);
    int mfd = open("/dev/mixer", O_RDONLY);
    if (mfd >= 0) {
        v = -1;
        r = nl_ioctl(mfd, MIX_READ_VOL, &v);
        printf("t373: 音 ミキサーの音量 戻り %ld 値 %x\n", r, v);
        close(mfd);
    }
    /* mute_off と同じ順で音量とミュートを解く: e90 → e80 に 0x10 → 1530 に 0xff → 1520 に 0x81。
       10:26 本人: 0x50(既定の音量)で「はっきり聞こえる」。10:27「もう少し音量を上げて」→ 表の一番大きい 0x20 にする
       (表 20 30 40 50 60 80 a8 ff の外の値は使わない)。起動の試験の「ピッ」は 10:27 に外した。
       10:28 本人「1(レジスタ)で 1 段階上げて」→ 0x50 の 1 段上の 0x40。データの 2 倍はやめた。
       10:31 本人「まだ小さい」→ もう 1 段上の 0x30。10:38 本人「音が小さい」→ 表の一番上の 0x20 */
    *e90 = 0x20u;
    *e80 = 0x10u;
    *g30 = 0xffu;
    *g20 = 0x81u;
    printf("t373: 音 後 1520=%x 1530=%x 1550=%x 1560=%x e80=%x e90=%x\n", *g20, *g30, *g50, *g60, *e80, *e90);
    dsp_fd = fd;
}
/* 20:4x: 動かしながら音の周波数を替える(11025 / 22050)。装置を RESET して形式と周波数を設定し直し、APU の表も作り直す
   (apu_setparams は APU の状態も初めに戻すので、切り替えた瞬間に鳴っている音は止まる。ゲームが次に書けばまた鳴る) */
extern void apu_setparams(double base_freq, int sample_rate, int refresh_rate, int sample_bits);
static void audio_set_rate(int hz)
{
    int v;
    long r;
    if (dsp_fd < 0) return;
    r = nl_ioctl(dsp_fd, 0x20005000u, 0);
    v = 0x10; nl_ioctl(dsp_fd, DSP_SETFMT, &v);
    v = 0; nl_ioctl(dsp_fd, 0xC0045003u, &v);
    v = hz;
    long r2 = nl_ioctl(dsp_fd, DSP_SPEED, &v);
    printf("t373: 音 周波数を %d に(RESET 戻り %ld、SPEED 戻り %ld 値 %d)\n", hz, r, r2, v);
    if (r2 >= 0 && v >= 8000 && v <= 48000) dsp_rate = v; else dsp_rate = hz;
    v = 2; nl_ioctl(dsp_fd, 0x80045010u, &v);   /* SETTRIGGER */
    apu_setparams(0, dsp_rate, 60, 16);
    a_fill = 0;
    a_frac = 0;
}
void osd_setsound(void (*playfunc)(void *buffer, int length)) { sound_play = playfunc; }
void osd_getsoundinfo(sndinfo_t *info)
{
    audio_open();
    info->sample_rate = dsp_rate;
    info->bps = 16;
}
/* nes_t373.c が 1 コマ計算するごとに呼ぶ */
void t373_audio_frame(void)
{
    if (dsp_fd < 0 || !sound_play) return;
    a_frac += (u32)dsp_rate;
    int n = (int)(a_frac / 60u);
    a_frac -= (u32)n * 60u;
    if (n > 512) n = 512;
    sound_play(abuf, n);
    /* 10:40 本人「細切れは直った。音がまだ少し小さい」。レジスタは表の一番上(0x20)なので、データを 2.5 倍にする
       (振れ幅の最大は約 11,000 → 約 27,500。上限を超えた分は切り詰める) */
    for (int i = 0; i < n; i++) {
        int s = abuf[i] * 2;      /* 10:43 本人「少し小さくして」→ 2.5 倍から 2 倍 */
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        abuf[i] = (short)s;
        int a = s < 0 ? -s : s;
        if (a > a_peak) a_peak = a;
    }
    const void *p = abuf;
    int bytes = n * 2;
    if (dsp_ch == 2) {
        for (int i = 0; i < n; i++) { sbuf[2 * i] = abuf[i]; sbuf[2 * i + 1] = abuf[i]; }
        p = sbuf;
        bytes = n * 4;
    }
    /* 断られた分を取っておく場所(16,384 バイト = 22050 Hz・16 ビット・1 チャンネルで約 0.37 秒)。
       今のコマの分を後ろに足し、頭から書けるだけ書く。あふれたら古い分(頭)から捨てる */
    if (bytes > A_FIFO) bytes = A_FIFO;
    if (a_fill + bytes > A_FIFO) {
        int drop = a_fill + bytes - A_FIFO;
        memmove(a_fifo, a_fifo + drop, (size_t)(a_fill - drop));
        a_fill -= drop;
        a_dropped += (u32)drop;
    }
    memcpy(a_fifo + a_fill, p, (size_t)bytes);
    a_fill += bytes;
    long w = write(dsp_fd, a_fifo, (size_t)a_fill);
    if (w > 0) {
        a_written += (u32)w;
        memmove(a_fifo, a_fifo + w, (size_t)(a_fill - w));
        a_fill -= (int)w;
    } else {
        a_skipped++;
    }
    if (a_fill > a_fill_max) a_fill_max = a_fill;
}

/* ---- 画面 ---- */
static u32 pal_word[256];
static u8 pal_y[256], pal_u[256], pal_v[256];
static int prev_valid;

static int init(int width, int height) { (void)width; (void)height; return 0; }
static void shutdown(void) {}
static int set_mode(int width, int height) { (void)width; (void)height; return 0; }

/* RGB → VYUY の 1 語(2 画素とも同じ色)。BT.601 の整数の式 */
/* 2026-11-29 20:2x 本人「亀とかカニが一番怒った時の色がとても薄くて見えにくい」。記録では OSD の面の値は計算どおりだったので、
   液晶の受け取り方(16〜235 か 0〜255 か)と色の濃さを、コントローラーの Y ボタンで切り替えて本人に選んでもらう。
   20:21 本人「ピンクではなくて薄い紫に見える」(ピンク 0x25 = RGB 255,117,182)。赤み(V)が弱いか青み(U)が強く出ていると見て、赤寄りの方式を入れた。
   方式 0: BT.601 の 16〜235(今まで)、1: 0〜255、2: 0〜255・青み 1.5 倍・赤み 1.5 倍、
   3: 0〜255・青み 1.2 倍・赤み 1.8 倍、4: 16〜235・青み 1.2 倍・赤み 1.8 倍 */
/* 2026-11-30 06:2x 本人「qbert のタイトルは 1,5 しか映らない。ゲーム中は 3 がいい。マリオブラザーズは 3,5 がいい」。
   0〜255 の方式(旧 1〜3)だけ Q*bert のタイトルが映らない。理由の見当は 2 つ(推測): ① 液晶への道で 0 と 255 が同期の合図
   (BT.656 の取っておきの値)として扱われる ② ほとんど真っ黒(0)の画面を信号なしと見なして暗くする。見分けるために組み直した。
   方式 0: 16〜235・青み 1.2・赤み 1.8(旧 4。両方のゲームで映って良かったので既定)、1: 0〜255・1.5 倍(旧 2)、
   2: 1 を 1〜254 に収める(① を確かめる)、3: 1 の黒を 16 に上げる(白は 255。② を確かめる)、4: 16〜235・1.5 倍 */
static const unsigned char cm_full[5] = { 0, 1, 1, 2, 0 };   /* 0: 16〜235、1: 0〜255、2: 16〜255 */
static const unsigned char cm_u10[5] = { 12, 15, 15, 15, 15 };
static const unsigned char cm_v10[5] = { 18, 15, 15, 15, 15 };
static const unsigned char cm_lo[5] = { 0, 0, 1, 0, 0 };       /* 3 つの値の下限 */
static const unsigned char cm_hi[5] = { 255, 255, 254, 255, 255 };
static rgb_t pal_src[256];
static int color_mode;
#define COLOR_MODES 5
static int clamp8(int x) { return x < 0 ? 0 : x > 255 ? 255 : x; }
static void build_palette(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        int r = pal_src[i].r, g = pal_src[i].g, b = pal_src[i].b, y, u, v;
        if (cm_full[color_mode] == 0) {
            y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
            u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
            v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
        } else {
            y = (77 * r + 150 * g + 29 * b + 128) >> 8;
            u = ((-43 * r - 85 * g + 128 * b + 128) >> 8) + 128;
            v = ((128 * r - 107 * g - 21 * b + 128) >> 8) + 128;
        }
        if (cm_full[color_mode] == 2)
            y = 16 + y * 239 / 255;
        u = 128 + (u - 128) * cm_u10[color_mode] / 10;
        v = 128 + (v - 128) * cm_v10[color_mode] / 10;
        y = clamp8(y); u = clamp8(u); v = clamp8(v);
        {
            int lo = cm_lo[color_mode], hi = cm_hi[color_mode];
            y = y < lo ? lo : y > hi ? hi : y;
            u = u < lo ? lo : u > hi ? hi : u;
            v = v < lo ? lo : v > hi ? hi : v;
        }
        pal_word[i] = (u32)v | ((u32)y << 8) | ((u32)u << 16) | ((u32)y << 24);
        pal_y[i] = (u8)y; pal_u[i] = (u8)u; pal_v[i] = (u8)v;
    }
    prev_valid = 0;   /* 色が変わったら、次のコマは全部書き直す */
}
static void set_palette(rgb_t *pal)
{
    memcpy(pal_src, pal, sizeof(pal_src));
    build_palette();
}

static void clear(uint8 color) { (void)color; }

static uint8 dummy_fb[NES_W * NES_VISIBLE_HEIGHT];
static bitmap_t *my_bmp;
/* vid_findmode が free_write の後に screen->width を読む(解放した後の読み出し。2026-11-28 に M1 の ASan で見つけた)ので、一度だけ作って解放しない */
static bitmap_t *lock_write(void) { if (!my_bmp) my_bmp = bmp_createhw(dummy_fb, NES_W, NES_VISIBLE_HEIGHT, NES_W); return my_bmp; }
static void free_write(int num_dirties, rect_t *dirty_rects) { (void)num_dirties; (void)dirty_rects; }

/* 256 x 高さの色番号の絵を、OSD の面に横 3 倍・縦は 600 行いっぱいに描く。
   横: NES の 2 画素 → 画面の 6 画素 = 3 語(c0c0 | c0c1 | c1c1)。真ん中の語は明るさを別々に、色差は 2 つの平均。
   縦: NES の y 行目を、画面の y*600/h 行目から (y+1)*600/h 行目の手前まで同じ中身で描く(240 行なら 2 回と 3 回の交互) */
/* 23:45: 全部を毎回書くと 1 秒 14 コマに落ちた(画面のメモリへの書き込みが上限に当たっている、と推測)。
   前のコマの色番号を覚えておき、2 画素の組が変わった所だけ書く */
#define MAX_H 240
static uint8 prev_px[MAX_H][NES_W] __attribute__((aligned(4)));
/* 21:1x: 前のコマと比べるのを 4 画素(32 ビット)ずつにする。同じなら 2 組をまとめて飛ばす(行の頭が 4 の倍数の番地のときだけ) */
#define SAME4(s, p, x) ((((x) & 2) == 0) && *(const u32 *)((s) + (x)) == *(const u32 *)((p) + (x)))
/* 20:4x に入れた 2 倍(512x480)の切り替えは、21:02 本人「画面が小さいと意味ない」で外した。3 倍だけ */
static void custom_blit(bitmap_t *bmp, int num_dirties, rect_t *dirty_rects)
{
    int y, x, h = bmp->height;
    (void)num_dirties; (void)dirty_rects;
    if (h > MAX_H) h = MAX_H;
    for (y = 0; y < h; y++) {
        const uint8 *s = bmp->line[y];
        uint8 *p = prev_px[y];
        int r0 = y * SCR_H / h, r1 = (y + 1) * SCR_H / h;
        int al = (((unsigned long)s) & 3) == 0;
        for (x = 0; x < NES_W; x += 2) {
            if (al && prev_valid && SAME4(s, p, x)) { x += 2; continue; }
            int c0 = s[x], c1 = s[x + 1];
            if (prev_valid && p[x] == c0 && p[x + 1] == c1) continue;
            p[x] = (uint8)c0; p[x + 1] = (uint8)c1;
            u32 w0 = pal_word[c0], w2 = pal_word[c1];
            u32 w1 = (u32)((pal_v[c0] + pal_v[c1]) >> 1) | ((u32)pal_y[c0] << 8) |
                     ((u32)((pal_u[c0] + pal_u[c1]) >> 1) << 16) | ((u32)pal_y[c1] << 24);
            int wx = DST_X / 2 + (x >> 1) * 3;
            for (int r = r0; r < r1; r++) {
                volatile u32 *d = row(r) + wx;
                d[0] = w0; d[1] = w1; d[2] = w2;
            }
        }
    }
    prev_valid = 1;
    frames_drawn++;
}

static viddriver_t t373_driver = {
    "T373 OSD 2x", init, shutdown, set_mode, set_palette, clear, lock_write, free_write, custom_blit, false
};

void osd_getvideoinfo(vidinfo_t *info)
{
    info->default_width = NES_W;
    info->default_height = NES_VISIBLE_HEIGHT;
    info->driver = &t373_driver;
}
void osd_togglefullscreen(int code) { (void)code; }

/* ---- 入力 ---- */
#define K_MENU 1
#define K_LEFT 2
#define K_RIGHT 3
#define K_OK 5
#define K_UP 7
#define K_DOWN 9
#define K_BACK 11

static u32 key_state;      /* 今押している NES のボタン(bit 0 A、1 B、2 SELECT、3 START、4 上、5 下、6 左、7 右) */
static int menu_held, start_pulse;
static u32 menu_since;
static int want_quit;

extern unsigned nl_ms(void);
static u32 ms_now(void) { return nl_ms(); }

static void send_event(int bit, int pressed)
{
    static const int map[8] = { event_joypad1_a, event_joypad1_b, event_joypad1_select, event_joypad1_start,
                                event_joypad1_up, event_joypad1_down, event_joypad1_left, event_joypad1_right };
    event_t h = event_get(map[bit]);
    if (h) h(pressed ? INP_STATE_MAKE : INP_STATE_BREAK);
}

/* ---- 使用率(2026-11-28 20:1x 本人「使用率を知りたい」) ----
   1. 仕事の割合: nes_t373.c が、1 コマの計算から描画までにかかった時間を足し上げる(t373_busy_us)。残りは次のコマの時刻を待つ空回り
   2. CPU 全体: /proc/stat の 1 行目(user nice system idle iowait irq softirq、単位はカーネルの刻み)と、
      /proc/self/stat の nesemu の utime・stime。空回りも CPU を使うので、全体の idle は 0 近くになる見込み(推測)
   3. 内訳: SIGALRM のたびに t373_stage を数えた回数 */
static int read_small(const char *path, char *b, int n)
{
    int fd = open(path, O_RDONLY, 0);
    if (fd < 0) return -1;
    long r = read(fd, b, (size_t)(n - 1));
    close(fd);
    if (r < 0) return -1;
    b[r] = 0;
    return (int)r;
}
static u32 cpu_last[8], self_last[2], stage_last[16], busy_last;
static int cpu_have, cpu_err_said;
static void print_usage(u32 wall_ms)
{
    extern unsigned t373_busy_us;
    char b[512];
    u32 cpu[8] = {0}, self[2] = {0};
    int ok_cpu = 0, ok_self = 0;
    u32 busy = t373_busy_us - busy_last;
    busy_last = t373_busy_us;
    u32 pm = wall_ms ? busy / wall_ms : 0;          /* マイクロ秒 ÷ ミリ秒 = 千分率 */
    printf("t373: 60 秒 仕事 %u.%u%%(計算から描画まで %u ms / %u ms。残りは次のコマを待つ空回り)\n",
           pm / 10, pm % 10, busy / 1000u, wall_ms);
    if (read_small("/proc/stat", b, sizeof(b)) > 3) {
        char *p = b + 3, *e;
        for (int k = 0; k < 8; k++) {
            unsigned long v = strtoul(p, &e, 10);
            if (e == p) break;
            cpu[k] = (u32)v;
            p = e;
        }
        ok_cpu = 1;
    } else if (!cpu_err_said) {
        cpu_err_said = 1;
        printf("t373: /proc/stat を読めない(errno %d)\n", errno);
    }
    if (read_small("/proc/self/stat", b, sizeof(b)) > 0) {
        char *q = strrchr(b, ')');
        if (q) {
            q++;
            int fld = 3;                              /* ) の次は 3 番目の欄(状態) */
            while (*q == ' ') q++;
            while (fld < 14 && *q) {
                while (*q && *q != ' ') q++;
                while (*q == ' ') q++;
                fld++;
            }
            char *e;
            self[0] = (u32)strtoul(q, &e, 10);          /* 14 番目 utime */
            self[1] = (u32)strtoul(e, 0, 10);           /* 15 番目 stime */
            ok_self = 1;
        }
    }
    if (ok_cpu && cpu_have) {
        u32 d[8], tot = 0;
        for (int k = 0; k < 8; k++) { d[k] = cpu[k] - cpu_last[k]; tot += d[k]; }
        u32 used = tot - d[3] - d[4];
        u32 upm = tot ? used * 1000u / tot : 0;        /* 刻みは 60 秒で 6,000〜60,000 なので 32 ビットに収まる */
        u32 su = ok_self ? self[0] - self_last[0] : 0, ss = ok_self ? self[1] - self_last[1] : 0;
        u32 spm = tot ? (su + ss) * 1000u / tot : 0;
        printf("t373: 60 秒 CPU 全体 %u.%u%%(/proc/stat の刻み: user %u nice %u system %u idle %u iowait %u irq %u softirq %u steal %u 合計 %u)"
               "うち nesemu %u.%u%%(user %u system %u)\n",
               upm / 10, upm % 10, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], tot,
               spm / 10, spm % 10, su, ss);
    }
    if (ok_cpu) { for (int k = 0; k < 8; k++) cpu_last[k] = cpu[k]; cpu_have = 1; }
    if (ok_self) { self_last[0] = self[0]; self_last[1] = self[1]; }
    {
        u32 c[16], tot = 0;
        for (int k = 0; k < 16; k++) { u32 v = stage_cnt[k]; c[k] = v - stage_last[k]; stage_last[k] = v; tot += c[k]; }
        extern unsigned t373_sleeps;
        static u32 sleeps_last;
        u32 sl = t373_sleeps - sleeps_last;
        sleeps_last = t373_sleeps;
        extern unsigned t373_bg_fast, t373_bg_slow, t373_bg_rebuild;
        printf("t373: 60 秒 内訳(割り込み %u 回のうち) 待ち %u 眠る %u PPU描く(背景 %u スプライト %u その他 %u) PPU描かない %u 6502 %u マッパー %u 走査線の後始末 %u "
               "GUI %u 画面へ写す %u 入力 %u 描かないコマの後 %u 音 %u 不明 %u(眠った回数 %u、背景の行 速い %u 元のまま %u 表の作り直し %u)\n",
               tot, c[1], c[12], c[13], c[14], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[0], sl,
               t373_bg_fast, t373_bg_slow, t373_bg_rebuild);
    }
}

/* ---- 使用率を下げる手の切り替え(2026-11-28 20:4x 本人「全部やってみよう」) ----
   60 秒の行を 2 回出すごとに次の方式へ進む。最後まで行ったら方式 0(今までどおり)で止まる */
struct t373_mode { int sleep, cap_skip, rate; const char *name; };
/* 22:02 本人が「2」(眠る・30 コマ/秒・22050 Hz)を選んだので、切り替えはやめてこの 1 つに固定する。
   試験の結果は own_nes/NOTES_sound_pad.md の「CPU の使用率」 */
static const struct t373_mode modes[] = {
    { 1, 1, 22050, "眠る・30 コマ/秒・22050 Hz(2026-11-28 22:02 本人が選んだ)" },
};
static int mode_idx, mode_windows;
static void mode_apply(int i)
{
    extern volatile int t373_sleep, t373_cap_skip;
    const struct t373_mode *m = &modes[i];
    t373_sleep = m->sleep;
    t373_cap_skip = m->cap_skip;
    if (m->rate != dsp_rate) audio_set_rate(m->rate);
    printf("t373: 方式 %d に切り替え: %s\n", i, m->name);
}
static void mode_step(void)
{
    int last = (int)(sizeof(modes) / sizeof(modes[0])) - 1;
    if (mode_idx >= last) return;
    if (++mode_windows < 2) return;
    mode_windows = 0;
    mode_idx++;
    mode_apply(mode_idx);
}

/* 20:4x: 画面のメモリへの書き込みの速さを、普通のメモリと比べる(キャッシュが効かない領域なら大きく遅い見込み)。
   始めに 1 回だけ。OSD の面の上から 20 行(黒のまま)に 1 語ずつ 614,400 回書く(21:1x: 時計が 10 ms 刻みだったので 10 倍にした) */
static void bench_write(void)
{
    extern unsigned nl_us(void);
    u32 black = (u32)128 | (16u << 8) | (128u << 16) | (16u << 24);
    volatile u32 *o = row(0);
    volatile u32 *m = (volatile u32 *)prev_px;     /* 61,440 バイト = 15,360 語。4 回まわす */
    unsigned t0 = nl_us();
    for (int i = 0; i < 614400; i++) o[i % 10240] = black;
    unsigned t1 = nl_us();
    for (int i = 0; i < 614400; i++) m[i % 15360] = black;
    unsigned t2 = nl_us();
    u32 sum = 0;
    for (int i = 0; i < 614400; i++) sum += o[i % 10240];
    unsigned t3 = nl_us();
    for (int i = 0; i < 614400; i++) sum += m[i % 15360];
    unsigned t4 = nl_us();
    memset(prev_px, 0, sizeof(prev_px));
    printf("t373: 書き込み 614,400 語(時計は 10 ms 刻み): 画面 %u us、普通のメモリ %u us。読み出し: 画面 %u us、普通のメモリ %u us(和 %x)\n",
           t1 - t0, t2 - t1, t3 - t2, t4 - t3, sum);
}

void osd_getinput(void)
{
    extern void t373_pad_poll(void);
    t373_pad_poll();     /* 11:0x: USB のゲームパッド(調べる版。記述子とレポートを記録に出すだけ) */
    int k = (int)((*(volatile const u32 *)REG_KEY >> 4) & 15);
    u32 now = 0;
    u32 st = 0;
    switch (k) {
    case K_LEFT: st = 1u << 6; break;
    case K_RIGHT: st = 1u << 7; break;
    case K_UP: st = 1u << 4; break;
    case K_DOWN: st = 1u << 5; break;
    case K_OK: st = 1u << 0; break;
    case K_BACK: st = 1u << 1; break;
    default: break;
    }
    /* メニュー: 押した瞬間に START を出し、数コマで離す。2 秒押し続けたら終わる */
    if (k == K_MENU) {
        now = ms_now();
        if (!menu_held) { menu_held = 1; menu_since = now; start_pulse = 6; }
        else if (now - menu_since > 2000u) want_quit = 1;
    } else {
        menu_held = 0;
    }
    if (start_pulse > 0) { st |= 1u << 3; start_pulse--; }
    {
        extern u32 t373_pad_bits(void);
        u32 pb = t373_pad_bits();
        st |= pb;   /* 11:1x: USB のコントローラー(XInput)を本体のボタンに重ねる */
        /* 22:5x 本人「セレクトとスタートを同時押しで戻る」: コントローラーの SELECT(BACK)と START を一緒に 1 秒押し続けたら、
           ゲームを終えて選ぶ画面に戻る(ゲームの中で一瞬だけ両方押す操作と分けるため 1 秒) */
        /* 2026-11-29 に入れた SELECT で記録(dump_t373.c の nesdump_NN.bin)を書く機能は、2026-11-30 20:57 本人「2」で外した。
           戻る操作(SELECT+START)で SELECT が先に入ると、本人の知らないうちに記録が書かれていた(推測)。
           記録の機能(dump_t373.c)はこのリポジトリには入れていない */
        /* 2026-11-29 20:2x: コントローラーの Y を押すたびに色の変換の方式を 0→1→2→3→4→0 と替える。
           左右の余白をその方式の黒で塗り直し、左下の余白に「方式の番号 + 1」個の白い四角を出す */
        {
            extern unsigned char t373_pad_last[];
            extern int t373_pad_last_len;
            static int prev_y;
            int ybtn = t373_pad_last_len >= 14 && (t373_pad_last[3] & 0x80);
            if (ybtn && !prev_y) {
                color_mode = (color_mode + 1) % COLOR_MODES;
                build_palette();
                u32 blk = pal_word[0x3F];        /* 0x3F は FCEUX の表で黒(0,0,0) */
                u32 wht = pal_word[0x30];        /* 0x30 は白 */
                for (int y = 0; y < SCR_H; y++) {
                    volatile u32 *r = row(y);
                    for (int x = 0; x < DST_X / 2; x++) { r[x] = blk; r[SCR_W / 2 - 1 - x] = blk; }
                }
                for (int k = 0; k <= color_mode; k++)
                    for (int y = SCR_H - 48; y < SCR_H - 16; y++) {
                        volatile u32 *r = row(y) + 8 + k * 12;
                        for (int x = 0; x < 8; x++) r[x] = wht;
                    }
                printf("t373: 色の変換の方式 %d\n", color_mode);
            }
            prev_y = ybtn;
        }
        static u32 combo_since;
        if ((pb & (1u << 2)) && (pb & (1u << 3))) {
            u32 t = ms_now();
            if (combo_since == 0) combo_since = t ? t : 1;
            else if (t - combo_since >= 1000u) { want_quit = 1; combo_since = 0; }
        } else {
            combo_since = 0;
        }
    }
    u32 chg = st ^ key_state;
    for (int b = 0; b < 8; b++)
        if (chg & (1u << b)) send_event(b, (st >> b) & 1);
    key_state = st;
    /* 60 秒ごとに、速さと音の目安を 1 行出す(12:2x に 5 秒ごとから減らした) */
    {
        extern unsigned t373_emulated;
        static u32 last_ms, last_alarm, last_frames, last_emu;
        u32 t = ms_now();
        if (last_ms == 0) last_ms = t;
        if (t - last_ms >= 60000u) {
            printf("t373: 60 秒 計算 %u(3600 で実時間)描画 %u 刻み %u 音 書けた %u 捨てた %u\n",
                   t373_emulated - last_emu, frames_drawn - last_frames, alarm_count - last_alarm, a_written, a_dropped);
            print_usage(t - last_ms);
            mode_step();
            a_written = a_dropped = 0;
            a_peak = 0;
            a_skipped = 0;
            a_fill_max = 0;
            last_ms = t;
            last_alarm = alarm_count;
            last_frames = frames_drawn;
            last_emu = t373_emulated;
        }
    }
    if (want_quit) {
        want_quit = 0;
        printf("t373: メニューの長押しで終わる(描いたコマ %u、使ったメモリ %u バイト)\n", frames_drawn, (unsigned)nl_heap_used());
        main_quit();
    }
}
void osd_getmouse(int *x, int *y, int *button) { *x = 0; *y = 0; *button = 0; }

/* ---- 始めと終わり ---- */
/* OSD の面の全部(1024x600、1,228,800 バイト)を写して黒で埋め、終わるときに戻す。
   23:43 本人「左右はメニュー画面の青い画面が残ってる」ので、描く範囲だけでなく面の全部にした。
   ヒープは 1.5MB。前の回の使用は写し 983,040 + その他 約 131,000 なので、今回は約 1,360,000 の見込み(推測) */
#define AREA_Y0 0
#define AREA_H  SCR_H
#define AREA_WW (SCR_W / 2)
#define AREA_X0W 0
/* 映像の面(写真の面。tboot の「Set MainR base address 0x00800000」= ユーザーの番地 0x60800000、1024x600、16 ビット)。
   OSD の面が透けて、下の面の ONKYO のロゴが見えた(2026-11-27 23:09 本人)ので、描く範囲の下も黒で埋める。
   23:35 から: 768x600 の写しはメモリが足りないので写さない(終わった後、写真のアプリが次の写真を描くまで黒のまま。推測) */
#define VID_BASE 0x60800000u
static volatile u32 *vrow(int y) { return (volatile u32 *)(VID_BASE + (u32)y * SCR_W * 2); }
static void osd_take(void)
{
    int x, y;
    /* 22:2x: ゲームを選ぶ画面(menu_t373.c)が先に面を写すので、2 回目は何もしない(写真のアプリの面を写したまま持っておく) */
    if (osd_taken) return;
    saved_reg = *(volatile u32 *)REG_OSD;
    saved_osd = malloc(AREA_WW * AREA_H * 4);
    u32 black = (u32)128 | (16u << 8) | (128u << 16) | (16u << 24);
    for (y = 0; y < AREA_H; y++) {
        volatile u32 *r = row(AREA_Y0 + y) + AREA_X0W;
        volatile u32 *v = vrow(AREA_Y0 + y) + AREA_X0W;
        for (x = 0; x < AREA_WW; x++) {
            if (saved_osd) saved_osd[y * AREA_WW + x] = r[x];
            r[x] = black;
            v[x] = black;
        }
    }
    *(volatile u32 *)REG_OSD = saved_reg | OSD_SHOW;
    osd_taken = 1;
    printf("t373: OSD 0x70401cf0 = 0x%x、描く範囲を写した %s\n", saved_reg, saved_osd ? "ok" : "NG(メモリ不足)");
    bench_write();
    mode_apply(0);
}

void t373_osd_take(void) { osd_take(); }

void osd_release(void)
{
    int x, y;
    if (!osd_taken) return;
    if (saved_osd)
        for (y = 0; y < AREA_H; y++) {
            volatile u32 *r = row(AREA_Y0 + y) + AREA_X0W;
            for (x = 0; x < AREA_WW; x++) r[x] = saved_osd[y * AREA_WW + x];
        }
    *(volatile u32 *)REG_OSD = saved_reg;
    osd_taken = 0;
    printf("t373: OSD を元に戻した\n");
}

void osd_shutdown(void)
{
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    setitimer(ITIMER_REAL, &it, 0);
    osd_release();
}

static int logprint(const char *s) { return printf("%s", s); }

static void on_term(int sig) { (void)sig; hard_quit = 1; emergency_exit("止める信号"); }
/* 2026-11-28: Q-bert で落ちたとき、OSD が黒いまま残った(次の起動で OSD の値が初めから 0x86)。落ちたときも OSD を戻す */
static void on_fault(int sig)
{
    nes6502_context c;
    nes6502_getcontext(&c);
    printf("t373: 落ちた(信号 %d、6502 の PC %04x、描いたコマ %u)\n", sig, (unsigned)c.pc_reg, frames_drawn);
    emergency_exit("落ちた");
}

int osd_init(void)
{
    log_chain_logfunc(logprint);
    nl_signal(SIGTERM, on_term);
    nl_signal(4, on_fault);    /* SIGILL */
    nl_signal(8, on_fault);    /* SIGFPE */
    nl_signal(10, on_fault);   /* SIGBUS(MIPS) */
    nl_signal(11, on_fault);   /* SIGSEGV */
    osd_take();
    return 0;
}

/* ---- ファイル名など(元の osd.c と同じ) ---- */
char configfilename[] = "na";
int osd_main(int argc, char *argv[])
{
    (void)argc; (void)argv;
    config.filename = configfilename;
    return main_loop("rom", system_autodetect);
}
void osd_fullname(char *fullname, const char *shortname) { strncpy(fullname, shortname, PATH_MAX); }
char *osd_newextension(char *string, char *ext) { (void)ext; return string; }
int osd_makesnapname(char *filename, int len) { (void)filename; (void)len; return -1; }

u32 t373_frames(void) { return frames_drawn; }
u32 t373_alarms(void) { return alarm_count; }
