/* M1 でゲームの画面を撮る(2026-11-29、本人「M1 のエミュレーションで撮って」。README の写真のため)。
   host_osd_ppu.c が元。フォトフレームと同じ nes_t373.c・nes_ppu_t373.c などを使い、決めたコマを PPM に書く。
   使い方: nesemu_shot <rom.nes> <秒> <出力の頭> <撮るコマ,…> [START を押すコマ,…] [A を押すコマ,…]
   押すのはそのコマから 6 コマの間。コマは描いたコマの数(フォトフレームと同じく 1 秒 30 コマ)。 */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <signal.h>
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

unsigned nl_ms(void) { struct timeval tv; gettimeofday(&tv, 0); return (unsigned)(tv.tv_sec * 1000 + tv.tv_usec / 1000); }
unsigned nl_us(void) { struct timeval tv; gettimeofday(&tv, 0); return (unsigned)(tv.tv_sec * 1000000u + tv.tv_usec); }
static void (*timer_func)(void);
static volatile unsigned alarm_count, frames_drawn;
static int host_seconds = 20;
static const char *prefix = "shot";
#define MAXL 32
static int shots[MAXL], nshots, starts[MAXL], nstarts, apress[MAXL], napress;

static int parse_list(const char *s, int *out)
{
    int n = 0;
    while (s && *s && n < MAXL) {
        out[n++] = atoi(s);
        s = strchr(s, ',');
        if (s) s++;
    }
    return n;
}

static int in_window(unsigned f, const int *l, int n)
{
    for (int i = 0; i < n; i++)
        if (f >= (unsigned)l[i] && f < (unsigned)l[i] + 6) return 1;
    return 0;
}

static void on_alarm(int sig)
{
    (void)sig;
    alarm_count++;
    if (timer_func) timer_func();
    if (alarm_count >= (unsigned)host_seconds * 60u) {
        fprintf(stderr, "shot: 描いたコマ %u で終わる\n", frames_drawn);
        exit(0);
    }
}

int osd_installtimer(int frequency, void *func, int funcsize, void *counter, int countersize)
{
    struct itimerval it;
    (void)funcsize; (void)counter; (void)countersize;
    timer_func = (void (*)(void))func;
    signal(SIGALRM, on_alarm);
    it.it_interval.tv_sec = 0;
    it.it_interval.tv_usec = 1000000 / frequency;
    it.it_value = it.it_interval;
    setitimer(ITIMER_REAL, &it, 0);
    return 0;
}

static void (*sound_play)(void *buffer, int length);
static unsigned audio_frac;
void osd_setsound(void (*playfunc)(void *buffer, int length)) { sound_play = playfunc; }
void osd_getsoundinfo(sndinfo_t *info) { info->sample_rate = 22050; info->bps = 16; }
void t373_audio_frame(void)
{
    static short buf[512];
    if (!sound_play) return;
    audio_frac += 22050;
    int n = (int)(audio_frac / 60);
    audio_frac -= (unsigned)n * 60;
    sound_play(buf, n);
}

static rgb_t host_pal[256];
static int init(int width, int height) { (void)width; (void)height; return 0; }
static void shutdown(void) {}
static int set_mode(int width, int height) { (void)width; (void)height; return 0; }
static void set_palette(rgb_t *pal) { memcpy(host_pal, pal, sizeof(host_pal)); }
static void clear(uint8 color) { (void)color; }
static uint8 dummy_fb[256 * NES_VISIBLE_HEIGHT];
static bitmap_t *my_bmp;
static bitmap_t *lock_write(void) { if (!my_bmp) my_bmp = bmp_createhw(dummy_fb, 256, NES_VISIBLE_HEIGHT, 256); return my_bmp; }
static void free_write(int n, rect_t *r) { (void)n; (void)r; }
static void custom_blit(bitmap_t *bmp, int n, rect_t *r)
{
    (void)n; (void)r;
    frames_drawn++;
    for (int i = 0; i < nshots; i++) {
        if ((unsigned)shots[i] != frames_drawn) continue;
        char name[256];
        snprintf(name, sizeof(name), "%s_%04u.ppm", prefix, frames_drawn);
        FILE *f = fopen(name, "wb");
        if (!f) continue;
        fprintf(f, "P6\n256 %d\n255\n", bmp->height);
        for (int y = 0; y < bmp->height; y++)
            for (int x = 0; x < 256; x++) {
                rgb_t c = host_pal[bmp->line[y][x]];
                fputc(c.r, f); fputc(c.g, f); fputc(c.b, f);
            }
        fclose(f);
        fprintf(stderr, "shot: %s\n", name);
    }
}
static viddriver_t host_driver = { "host", init, shutdown, set_mode, set_palette, clear, lock_write, free_write, custom_blit, false };
void osd_getvideoinfo(vidinfo_t *info) { info->default_width = 256; info->default_height = NES_VISIBLE_HEIGHT; info->driver = &host_driver; }
void osd_togglefullscreen(int code) { (void)code; }

void osd_getinput(void)
{
    static int last_st, last_a;
    int st = in_window(frames_drawn, starts, nstarts);
    int a = in_window(frames_drawn, apress, napress);
    if (st != last_st) {
        event_t h = event_get(event_joypad1_start);
        if (h) h(st ? INP_STATE_MAKE : INP_STATE_BREAK);
        last_st = st;
    }
    if (a != last_a) {
        event_t h = event_get(event_joypad1_a);
        if (h) h(a ? INP_STATE_MAKE : INP_STATE_BREAK);
        last_a = a;
    }
}
void osd_getmouse(int *x, int *y, int *button) { *x = 0; *y = 0; *button = 0; }
void osd_shutdown(void) {}
static int logprint(const char *s) { (void)s; return 0; }
int osd_init(void) { log_chain_logfunc(logprint); return 0; }
char configfilename[] = "na";
int osd_main(int argc, char *argv[]) { (void)argc; (void)argv; config.filename = configfilename; return main_loop("rom", system_autodetect); }
void osd_fullname(char *fullname, const char *shortname) { strncpy(fullname, shortname, PATH_MAX); }
char *osd_newextension(char *string, char *ext) { (void)ext; return string; }
int osd_makesnapname(char *filename, int len) { (void)filename; (void)len; return -1; }

static char *rom_buffer;
char *osd_getromdata(void) { return rom_buffer; }
int main(int argc, char *argv[])
{
    if (argc < 5) { fprintf(stderr, "使い方: %s <rom.nes> <秒> <出力の頭> <撮るコマ,…> [START,…] [A,…]\n", argv[0]); return 1; }
    host_seconds = atoi(argv[2]);
    prefix = argv[3];
    nshots = parse_list(argv[4], shots);
    if (argc > 5) nstarts = parse_list(argv[5], starts);
    if (argc > 6) napress = parse_list(argv[6], apress);
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "開けない %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    rom_buffer = malloc(n + 16);
    if (fread(rom_buffer, 1, n, f) != (size_t)n) return 1;
    fclose(f);
    return nofrendo_main(argc, argv);
}
