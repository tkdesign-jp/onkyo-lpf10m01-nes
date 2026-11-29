#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nofrendo.h" // Nofrendo 核心头文件

// --- 全局变量 ---
// 我们需要一个全局缓冲区来存储 ROM 数据，
// 因为 osd_getromdata() 需要在 main() 之后返回它。
static char* rom_buffer = NULL;
static long rom_size = 0;

/**
 * @brief (重写) Nofrendo 核心会调用此函数来获取 ROM 数据。
 * 我们不再从 Flash mmap，而是返回从文件加载的全局 rom_buffer。
 *
 * * 替换 ESP32 的 osd_getromdata()
 */
char *osd_getromdata() {
    printf("Nofrendo Core: 正在请求 ROM 数据 (大小: %ld 字节)\n", rom_size);
    return rom_buffer;
}

/**
 * @brief (重写) Linux 程序的标准 C 入口点
 *
 * * 替换 ESP32 的 app_main()
 */
int main(int argc, char *argv[])
{
    // 1. 检查命令行参数
    if (argc < 2) {
        fprintf(stderr, "用法: %s <rom_file.nes>\n", argv[0]);
        return 1;
    }

    const char* rom_filepath = argv[1];
    printf("正在加载 ROM: %s\n", rom_filepath);

    // 2. [标准 Linux 方式] 加载 ROM 文件到内存
    FILE *f = fopen(rom_filepath, "rb");
    if (f == NULL) {
        perror("错误: 无法打开 ROM 文件");
        return 1;
    }

    // 获取文件大小
    fseek(f, 0, SEEK_END);
    rom_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    // 分配内存
    rom_buffer = (char*)malloc(rom_size);
    if (rom_buffer == NULL) {
        fprintf(stderr, "错误: 无法为 ROM 分配内存 (需要 %ld 字节)\n", rom_size);
        fclose(f);
        return 1;
    }

    // 读取文件到内存
    if (fread(rom_buffer, 1, rom_size, f) != rom_size) {
        fprintf(stderr, "错误: 读取 ROM 文件失败\n");
        free(rom_buffer);
        fclose(f);
        return 1;
    }
    
    fclose(f);
    printf("ROM 加载成功 (大小: %ld 字节)\n", rom_size);

    // 3. 启动 Nofrendo 核心
    // (我们把 argc 和 argv 传进去，因为 nofrendo_main 会把它们传给 osd_main)
    printf("启动 NoFrendo 核心...\n");
    nofrendo_main(argc, argv);

    // 4. 清理
    // (如果 nofrendo_main 退出)
    printf("NoFrendo 核心已退出。正在清理...\n");
    free(rom_buffer);
    rom_buffer = NULL;
    
    // 注意: osd_shutdown() 应该由 nofrendo 核心在退出时自动调用，
    // 它会负责调用 fb_cleanup() 和 input_cleanup()。

    return 0;
}
