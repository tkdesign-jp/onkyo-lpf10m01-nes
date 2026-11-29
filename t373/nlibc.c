/*
 * nlibc: フォトフレーム(Linux 2.6.14・MIPS32・libc なし)向けの小さな標準ライブラリの代わり。2026-11-27。
 * musl の静的リンクは起動の直後に落ちた(set_thread_area が無い見込み)ので、repmenu と同じく libc を使わずに作る。
 * 宣言は zig が持つ musl のヘッダを使い、中身はここで書く。スレッドは使わない。
 */
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <sys/time.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>

/* ---- システムコール(MIPS o32、番号は 4000 から) ---- */
long nl_sc(long n, long a, long b, long c, long d)
{
    register long v0 __asm__("$2") = n;
    register long a0 __asm__("$4") = a;
    register long a1 __asm__("$5") = b;
    register long a2 __asm__("$6") = c;
    register long a3 __asm__("$7") = d;
    __asm__ volatile("syscall" : "+r"(v0), "+r"(a3) : "r"(a0), "r"(a1), "r"(a2)
                     : "$1", "$3", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15",
                       "$24", "$25", "hi", "lo", "memory");
    return a3 ? -v0 : v0;
}
#define NR_exit         4001
#define NR_read         4003
#define NR_write        4004
#define NR_open         4005
#define NR_close        4006
#define NR_lseek        4019
#define NR_getpid       4020
#define NR_kill         4037
#define NR_gettimeofday 4078
#define NR_setitimer    4104
#define NR_nanosleep    4166
#define NR_rt_sigaction 4194
#define NR_exit_group   4246

static int g_errno;
int *__errno_location(void) { return &g_errno; }

static long ret_err(long r) { if (r < 0) { g_errno = (int)-r; return -1; } return r; }
ssize_t read(int fd, void *b, size_t n) { return ret_err(nl_sc(NR_read, fd, (long)b, (long)n, 0)); }
ssize_t write(int fd, const void *b, size_t n) { return ret_err(nl_sc(NR_write, fd, (long)b, (long)n, 0)); }
int open(const char *p, int f, ...) { va_list ap; va_start(ap, f); int m = va_arg(ap, int); va_end(ap); return (int)ret_err(nl_sc(NR_open, (long)p, f, m, 0)); }
int close(int fd) { return (int)ret_err(nl_sc(NR_close, fd, 0, 0, 0)); }
off_t lseek(int fd, off_t o, int w) { return ret_err(nl_sc(NR_lseek, fd, (long)o, w, 0)); }
pid_t getpid(void) { return (pid_t)nl_sc(NR_getpid, 0, 0, 0, 0); }
int kill(pid_t p, int s) { return (int)ret_err(nl_sc(NR_kill, p, s, 0, 0)); }
/* 2026-11-28: 音(/dev/dsp、OSS)の設定に使う。MIPS o32 の ioctl は 4054 */
long nl_ioctl(int fd, unsigned long req, void *arg) { return nl_sc(4054, fd, (long)req, (long)arg, 0); }
/* 2026-11-27 23:05: zig の musl のヘッダの time_t は 64 ビット。カーネル 2.6.14 は 32 ビットの long の形で読み書きするので、
   ここで詰め替える(そのまま渡すと、setitimer の 16.6 ミリ秒が「最初は 16,666 秒後・間隔 0」と読まれてタイマーが鳴らなかった) */
struct k_timeval { long sec; long usec; };
struct k_itimerval { struct k_timeval interval, value; };
struct k_timespec { long sec; long nsec; };
int gettimeofday(struct timeval *restrict tv, void *restrict tz)
{
    struct k_timeval k;
    long r = nl_sc(NR_gettimeofday, (long)&k, 0, 0, 0);
    (void)tz;
    if (r < 0) return (int)ret_err(r);
    tv->tv_sec = k.sec;
    tv->tv_usec = k.usec;
    return 0;
}
int setitimer(int which, const struct itimerval *restrict n, struct itimerval *restrict o)
{
    struct k_itimerval k;
    (void)o;
    k.interval.sec = (long)n->it_interval.tv_sec;
    k.interval.usec = (long)n->it_interval.tv_usec;
    k.value.sec = (long)n->it_value.tv_sec;
    k.value.usec = (long)n->it_value.tv_usec;
    return (int)ret_err(nl_sc(NR_setitimer, which, (long)&k, 0, 0));
}
int nanosleep(const struct timespec *a, struct timespec *b)
{
    struct k_timespec k;
    (void)b;
    k.sec = (long)a->tv_sec;
    k.nsec = a->tv_nsec;
    return (int)ret_err(nl_sc(NR_nanosleep, (long)&k, 0, 0, 0));
}
int usleep(unsigned us) { struct timespec t = {us / 1000000, (long)(us % 1000000) * 1000}; return nanosleep(&t, 0); }
_Noreturn void _exit(int c) { nl_sc(NR_exit_group, c, 0, 0, 0); nl_sc(NR_exit, c, 0, 0, 0); for (;;) {} }
_Noreturn void exit(int c) { _exit(c); }
_Noreturn void abort(void) { write(2, "abort\n", 6); _exit(134); }

/* rt_sigaction のカーネルの形(MIPS): flags, handler, mask(128 ビット)。MIPS のカーネルは戻りの命令を自分で用意する */
struct k_sigaction { unsigned long flags; void (*handler)(int); unsigned long mask[4]; };
int nl_signal(int sig, void (*h)(int))
{
    struct k_sigaction a;
    memset(&a, 0, sizeof(a));
    a.handler = h;
    a.flags = 0x10000000; /* SA_RESTART(MIPS) */
    return (int)ret_err(nl_sc(NR_rt_sigaction, sig, (long)&a, 0, 16));
}

/* ---- 文字列 ---- */
void *memcpy(void *restrict d, const void *restrict s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if ((((uintptr_t)a | (uintptr_t)b | n) & 3) == 0) {
        uint32_t *x = d; const uint32_t *y = s;
        for (n /= 4; n; n--) *x++ = *y++;
        return d;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
void *memset(void *d, int c, size_t n)
{
    unsigned char *a = d;
    if ((((uintptr_t)a | n) & 3) == 0) {
        uint32_t v = (uint8_t)c; v |= v << 8; v |= v << 16;
        uint32_t *x = d;
        for (n /= 4; n; n--) *x++ = v;
        return d;
    }
    while (n--) *a++ = (unsigned char)c;
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
int bcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
/* sin・cos: パレットを作るときに数十回使うだけなので、範囲を [-π, π] に寄せてテイラー展開で求める */
static double nl_wrap(double x)
{
    const double pi2 = 6.283185307179586;
    while (x > 3.141592653589793) x -= pi2;
    while (x < -3.141592653589793) x += pi2;
    return x;
}
double sin(double x)
{
    x = nl_wrap(x);
    double t = x, s = x, x2 = x * x;
    for (int i = 1; i < 12; i++) { t = -t * x2 / ((2 * i) * (2 * i + 1)); s += t; }
    return s;
}
double cos(double x) { return sin(x + 1.5707963267948966); }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
char *strcpy(char *restrict d, const char *restrict s) { char *r = d; while ((*d++ = *s++)) {} return r; }
char *strncpy(char *restrict d, const char *restrict s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}
char *strcat(char *restrict d, const char *restrict s) { strcpy(d + strlen(d), s); return d; }
char *strncat(char *restrict d, const char *restrict s, size_t n)
{
    char *p = d + strlen(d);
    while (n-- && *s) *p++ = *s++;
    *p = 0;
    return d;
}
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) return 0; }
    return 0;
}
int strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}
int strncasecmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
        if (x != y) return x - y;
        if (!x) return 0;
    }
    return 0;
}
char *strchr(const char *s, int c) { for (; ; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strrchr(const char *s, int c) { const char *r = 0; for (; ; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *strstr(const char *h, const char *n)
{
    size_t k = strlen(n);
    for (; *h; h++) if (!strncmp(h, n, k)) return (char *)h;
    return k ? 0 : (char *)h;
}
#undef isspace
#undef isdigit
#undef isalpha
#undef isalnum
#undef tolower
#undef toupper
int tolower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
int isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
long strtol(const char *s, char **e, int base)
{
    long v = 0; int neg = 0;
    while (isspace((unsigned char)*s)) s++;
    if (*s == '-' || *s == '+') neg = (*s++ == '-');
    if ((base == 0 || base == 16) && s[0] == '0' && (s[1] | 32) == 'x') { s += 2; base = 16; }
    if (base == 0) base = 10;
    for (;; s++) {
        int d;
        if (isdigit((unsigned char)*s)) d = *s - '0';
        else if (isalpha((unsigned char)*s)) d = (*s | 32) - 'a' + 10;
        else break;
        if (d >= base) break;
        v = v * base + d;
    }
    if (e) *e = (char *)s;
    return neg ? -v : v;
}
unsigned long strtoul(const char *s, char **e, int base) { return (unsigned long)strtol(s, e, base); }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }

/* ---- メモリ: 静的な大きな領域から切り出す。free は前回の切り出しなら戻す、ほかは捨てる ---- */
/* 2026-11-27 23:01: 6MB では実機で読み込みの直後に SIGKILL(空きメモリが約 4MB しか無い見込み)。1.5MB にした */
#define HEAP_SIZE (1536u << 10)
static unsigned char heap[HEAP_SIZE] __attribute__((aligned(16)));
static size_t heap_top;
struct blk { size_t size; size_t pad[3]; };
void *malloc(size_t n)
{
    size_t need = (sizeof(struct blk) + n + 15) & ~(size_t)15;
    if (heap_top + need > HEAP_SIZE) { write(2, "nlibc: out of memory\n", 21); return 0; }
    struct blk *b = (struct blk *)(heap + heap_top);
    b->size = need;
    heap_top += need;
    return b + 1;
}
void free(void *p)
{
    if (!p) return;
    struct blk *b = (struct blk *)p - 1;
    if ((unsigned char *)b < heap || (unsigned char *)b >= heap + HEAP_SIZE) return; /* 切り出した物でない(ROM の中など) */
    if ((unsigned char *)b + b->size == heap + heap_top) heap_top -= b->size;
}
void *calloc(size_t a, size_t b) { void *p = malloc(a * b); if (p) memset(p, 0, a * b); return p; }
void *realloc(void *p, size_t n)
{
    if (!p) return malloc(n);
    struct blk *b = (struct blk *)p - 1;
    size_t old = b->size - sizeof(struct blk);
    if (n <= old) return p;
    void *q = malloc(n);
    if (q) { memcpy(q, p, old); free(p); }
    return q;
}
char *strdup(const char *s) { size_t n = strlen(s) + 1; char *p = malloc(n); if (p) memcpy(p, s, n); return p; }
size_t nl_heap_used(void) { return heap_top; }

static unsigned long rnd = 1;
int rand(void) { rnd = rnd * 1103515245 + 12345; return (int)((rnd >> 16) & 0x7fff); }
void srand(unsigned s) { rnd = s; }
time_t time(time_t *t) { struct timeval tv; gettimeofday(&tv, 0); if (t) *t = tv.tv_sec; return tv.tv_sec; }
/* 時刻(ミリ秒)。カーネルの形で直接読む */
unsigned nl_ms(void) { struct k_timeval k; nl_sc(NR_gettimeofday, (long)&k, 0, 0, 0); return (unsigned)(k.sec * 1000 + k.usec / 1000); }
/* 時刻(マイクロ秒、32 ビットで回る。差だけ使う)。2026-11-28 20:1x: 使用率を測るため */
unsigned nl_us(void) { struct k_timeval k; nl_sc(NR_gettimeofday, (long)&k, 0, 0, 0); return (unsigned)k.sec * 1000000u + (unsigned)k.usec; }
int atexit(void (*f)(void)) { (void)f; return 0; }

/* ---- 書式つきの出力(%d %i %u %x %X %c %s %p %f は小数 2 桁、幅・0 詰め・- 左寄せ・l) ---- */
struct outb { char *p; size_t n, len; };
static void ob_put(struct outb *o, char c) { if (o->len + 1 < o->n) o->p[o->len] = c; o->len++; }
static void ob_num(struct outb *o, unsigned long v, int base, int upper, int neg, int width, int zero, int left)
{
    char t[24]; int i = 0;
    const char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { t[i++] = dg[v % (unsigned)base]; v /= (unsigned)base; } while (v);
    int len = i + (neg ? 1 : 0);
    if (!left && !zero) while (width-- > len) ob_put(o, ' ');
    if (neg) ob_put(o, '-');
    if (!left && zero) while (width-- > len) ob_put(o, '0');
    while (i) ob_put(o, t[--i]);
    if (left) while (width-- > len) ob_put(o, ' ');
}
int vsnprintf(char *restrict buf, size_t n, const char *restrict f, va_list ap)
{
    struct outb o = {buf, n, 0};
    for (; *f; f++) {
        if (*f != '%') { ob_put(&o, *f); continue; }
        f++;
        int left = 0, zero = 0, width = 0, lng = 0;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+' || *f == ' ' || *f == '#') {} else break; }
        if (*f == '*') { width = va_arg(ap, int); f++; }
        while (isdigit((unsigned char)*f)) width = width * 10 + (*f++ - '0');
        if (*f == '.') { f++; while (isdigit((unsigned char)*f) || *f == '*') { if (*f == '*') (void)va_arg(ap, int); f++; } }
        while (*f == 'l' || *f == 'h' || *f == 'z') { if (*f == 'l') lng++; f++; }
        switch (*f) {
        case 'd': case 'i': { long v = lng ? va_arg(ap, long) : va_arg(ap, int); ob_num(&o, v < 0 ? -(unsigned long)v : (unsigned long)v, 10, 0, v < 0, width, zero, left); break; }
        case 'u': ob_num(&o, lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned), 10, 0, 0, width, zero, left); break;
        case 'x': case 'X': ob_num(&o, lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned), 16, *f == 'X', 0, width, zero, left); break;
        case 'p': ob_put(&o, '0'); ob_put(&o, 'x'); ob_num(&o, (unsigned long)va_arg(ap, void *), 16, 0, 0, 8, 1, 0); break;
        case 'c': ob_put(&o, (char)va_arg(ap, int)); break;
        case 's': { const char *s = va_arg(ap, const char *); if (!s) s = "(null)"; int l = (int)strlen(s);
                    if (!left) while (width-- > l) ob_put(&o, ' ');
                    while (*s) ob_put(&o, *s++);
                    if (left) while (width-- > l) ob_put(&o, ' ');
                    break; }
        case 'f': { double v = va_arg(ap, double); if (v < 0) { ob_put(&o, '-'); v = -v; }
                    unsigned long ip = (unsigned long)v; ob_num(&o, ip, 10, 0, 0, 0, 0, 0); ob_put(&o, '.');
                    ob_num(&o, (unsigned long)((v - ip) * 100), 10, 0, 0, 2, 1, 0); break; }
        case '%': ob_put(&o, '%'); break;
        default: ob_put(&o, '%'); if (*f) ob_put(&o, *f); else f--; break;
        }
    }
    if (n) buf[o.len < n ? o.len : n - 1] = 0;
    return (int)o.len;
}
int snprintf(char *restrict b, size_t n, const char *restrict f, ...) { va_list ap; va_start(ap, f); int r = vsnprintf(b, n, f, ap); va_end(ap); return r; }
int vsprintf(char *restrict b, const char *restrict f, va_list ap) { return vsnprintf(b, 4096, f, ap); }
int sprintf(char *restrict b, const char *restrict f, ...) { va_list ap; va_start(ap, f); int r = vsnprintf(b, 4096, f, ap); va_end(ap); return r; }

/* ---- FILE: 標準出力と標準の誤りだけ。fopen はいつも失敗(ROM はメモリから読む作り) ---- */
struct _IO_FILE { int fd; };
static struct _IO_FILE f_out = {1}, f_err = {2}, f_in = {0};
FILE *const stdout = &f_out;
FILE *const stderr = &f_err;
FILE *const stdin = &f_in;
int vfprintf(FILE *restrict fp, const char *restrict f, va_list ap)
{
    char b[512];
    int r = vsnprintf(b, sizeof(b), f, ap);
    write(fp->fd, b, (size_t)(r < (int)sizeof(b) ? r : (int)sizeof(b) - 1));
    return r;
}
int fprintf(FILE *restrict fp, const char *restrict f, ...) { va_list ap; va_start(ap, f); int r = vfprintf(fp, f, ap); va_end(ap); return r; }
int vprintf(const char *restrict f, va_list ap) { return vfprintf(stdout, f, ap); }
int printf(const char *restrict f, ...) { va_list ap; va_start(ap, f); int r = vfprintf(stdout, f, ap); va_end(ap); return r; }
int puts(const char *s) { write(1, s, strlen(s)); write(1, "\n", 1); return 0; }
int fputs(const char *restrict s, FILE *restrict fp) { write(fp->fd, s, strlen(s)); return 0; }
int putchar(int c) { char x = (char)c; write(1, &x, 1); return c; }
int fputc(int c, FILE *fp) { char x = (char)c; write(fp->fd, &x, 1); return c; }
int fflush(FILE *fp) { (void)fp; return 0; }
FILE *fopen(const char *restrict p, const char *restrict m) { (void)p; (void)m; g_errno = ENOENT; return 0; }
int fclose(FILE *fp) { (void)fp; return 0; }
size_t fread(void *restrict b, size_t s, size_t n, FILE *restrict fp) { (void)b; (void)s; (void)n; (void)fp; return 0; }
size_t fwrite(const void *restrict b, size_t s, size_t n, FILE *restrict fp) { if (fp == stdout || fp == stderr) write(fp->fd, b, s * n); return n; }
int fgetc(FILE *fp) { (void)fp; return EOF; }
char *fgets(char *restrict s, int n, FILE *restrict fp) { (void)s; (void)n; (void)fp; return 0; }
int fseek(FILE *fp, long o, int w) { (void)fp; (void)o; (void)w; return -1; }
long ftell(FILE *fp) { (void)fp; return -1; }
int feof(FILE *fp) { (void)fp; return 1; }

/* ---- 起動 ---- */
extern int main(int, char **);
void nl_cstart(long *sp)
{
    int argc = (int)sp[0];
    char **argv = (char **)(sp + 1);
    exit(main(argc, argv));
}
__asm__(
    ".text\n"
    ".global rd_start\n"
    ".set noreorder\n"
    "rd_start:\n"
    "  lui $gp, %hi(_gp)\n"
    "  addiu $gp, $gp, %lo(_gp)\n"
    "  move $fp, $0\n"
    "  move $a0, $sp\n"
    "  li $t0, -16\n"
    "  and $sp, $sp, $t0\n"
    "  addiu $sp, $sp, -32\n"
    "  jal nl_cstart\n"
    "  nop\n"
    "1: b 1b\n"
    "  nop\n"
    ".set reorder\n");
