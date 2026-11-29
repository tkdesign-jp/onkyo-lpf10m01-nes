/*
 * kbddrain: /dev/kbd に溜まったボタンの押下を読み捨てる。2026-11-27。
 * 修復メニューの間(アプリ last_app は kill -STOP で止めてある)に押したボタンは、キーパッドのドライバに溜まり、
 * アプリを再開(kill -CONT)するとアプリがまとめて受け取る(19:0x に入力元が切り替わった)。再開の直前にこれを動かす。
 * 待たない形(O_NONBLOCK)で開いて、読めなくなるまで読む。万一読み出しが止まっても 2 秒で終わる(alarm)。
 * 読めたバイト数を出す。0 なら、ドライバの溜め場所は開いた人ごとに別で、このやり方は効かない。
 * 機器への書き込みは無い(読むだけ)。起動とシステムコールの作りは repmenu.c と同じ。
 */
typedef unsigned int u32;

static long sc3(long n, long a, long b, long c)
{
    register long v0 __asm__("$2") = n;
    register long a0 __asm__("$4") = a;
    register long a1 __asm__("$5") = b;
    register long a2 __asm__("$6") = c;
    register long a3 __asm__("$7");
    __asm__ volatile("syscall" : "+r"(v0), "=r"(a3) : "r"(a0), "r"(a1), "r"(a2)
                     : "$1", "$3", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15",
                       "$24", "$25", "hi", "lo", "memory");
    return a3 ? -v0 : v0;
}
#define NR_read   4003
#define NR_write  4004
#define NR_open   4005
#define NR_close  4006
#define NR_alarm  4027
#define O_NONBLOCK_MIPS 0x80

static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void put(const char *s) { sc3(NR_write, 1, (long)s, slen(s)); }
static void putdec(long v)
{
    char b[16]; int i = 15, neg = v < 0;
    u32 u = (u32)(neg ? -v : v);
    b[i] = 0;
    do { b[--i] = (char)('0' + u % 10); u /= 10; } while (u);
    if (neg) b[--i] = '-';
    put(b + i);
}

static unsigned char buf[256];

int cmain(void)
{
    long fd, r, total = 0, n;
    sc3(NR_alarm, 2, 0, 0);
    fd = sc3(NR_open, (long)"/dev/kbd", O_NONBLOCK_MIPS, 0);
    if (fd < 0) { put("kbddrain: open の返り値 "); putdec(fd); put("\n"); return 1; }
    for (n = 0; n < 100; n++) {
        r = sc3(NR_read, fd, (long)buf, sizeof(buf));
        if (r <= 0) break;
        total += r;
    }
    sc3(NR_close, fd, 0, 0);
    put("kbddrain: 読み捨てたバイト数 "); putdec(total);
    put(" 読んだ回数 "); putdec(n); put(" 最後の返り値 "); putdec(r); put("\n");
    return 0;
}

__asm__(
    ".text\n"
    ".global rd_start\n"
    ".set noreorder\n"
    "rd_start:\n"
    "  lui $gp, %hi(_gp)\n"
    "  addiu $gp, $gp, %lo(_gp)\n"
    "  move $fp, $0\n"
    "  addiu $sp, $sp, -32\n"
    "  jal cmain\n"
    "  nop\n"
    "  move $a0, $v0\n"
    "  li $v0, 4001\n"
    "  syscall\n"
    "1: b 1b\n"
    "  nop\n"
    ".set reorder\n");
