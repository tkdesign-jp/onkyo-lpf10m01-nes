#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <stdint.h>

// --- 全局变量 ---
static int fbfd = -1;                     // Framebuffer 文件描述符
static char *fbp = 0;                     // mmap 映射的显存指针
static struct fb_var_screeninfo vinfo;    // 可变屏幕信息
static struct fb_fix_screeninfo finfo;    // 固定屏幕信息
static long int screensize = 0;           // 显存总大小
static int line_length = 0;               // 屏幕一行的字节数 (stride)

/**
 * @brief 关键: 从 osd_linux.c 引入 16-bit 调色板
 * Nofrendo 在 set_palette() 中填充这个数组。
 * 我们用它来把 8-bit 索引转换成 16-bit RGB565 颜色。
 */
extern uint16_t myPalette[256];


void fb_init(void) {
    fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd == -1) {
        perror("Error: cannot open framebuffer device");
        exit(1);
    }

    // 获取固定屏幕信息
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) == -1) {
        perror("Error reading fixed information");
        exit(2);
    }
    
    // 获取可变屏幕信息
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == -1) {
        perror("Error reading variable information");
        exit(3);
    }
    
    printf("Framebuffer Info: %dx%d, %d bpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel);

    // 检查我们的假设是否成立 (16bpp, RGB565)
    if (vinfo.bits_per_pixel != 16 || vinfo.red.offset != 11 || vinfo.green.offset != 5 || vinfo.blue.offset != 0) {
        fprintf(stderr, "Warning: Framebuffer is not 16bpp RGB565. Color mismatch may occur.\n");
        // 如果你的屏幕是 32bpp (ARGB8888)，fb_blit_lines 里的转换逻辑需要修改
    }

    // 存储屏幕参数
    screensize = finfo.smem_len;
    line_length = finfo.line_length; // 一行的字节数 (stride)

    // mmap 显存
    fbp = (char *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbp == (char *)-1) {
        perror("Error: failed to map framebuffer device to memory");
        exit(4);
    }
    // Debug
    printf("--- Framebuffer Info ---\n");
    printf("vinfo.xres: %u\n", vinfo.xres); // 可见宽度
    printf("vinfo.yres: %u\n", vinfo.yres); // 可见高度
    printf("vinfo.xres_virtual: %u\n", vinfo.xres_virtual); // 虚拟宽度
    printf("vinfo.yres_virtual: %u\n", vinfo.yres_virtual); // 虚拟高度
    printf("vinfo.xoffset: %u\n", vinfo.xoffset); // 水平偏移
    printf("vinfo.yoffset: %u\n", vinfo.yoffset); // 垂直偏移
    printf("vinfo.bits_per_pixel: %u\n", vinfo.bits_per_pixel); // 色深
    printf("vinfo.red: offset=%u, length=%u, msb_right=%u\n", vinfo.red.offset, vinfo.red.length, vinfo.red.msb_right);
    printf("vinfo.green: offset=%u, length=%u, msb_right=%u\n", vinfo.green.offset, vinfo.green.length, vinfo.green.msb_right);
    printf("vinfo.blue: offset=%u, length=%u, msb_right=%u\n", vinfo.blue.offset, vinfo.blue.length, vinfo.blue.msb_right);
    printf("finfo.line_length: %u\n", finfo.line_length); // 行步长 (字节)
    printf("finfo.smem_len: %u\n", finfo.smem_len); // 总显存大小
    printf("------------------------\n");
    // **** 添加结束 ****
    
    printf("Framebuffer mmap'd successfully. Stride: %d bytes.\n", line_length);
}

void fb_cleanup(void) {
    if (fbp) {
        munmap(fbp, screensize);
    }
    if (fbfd >= 0) {
        close(fbfd);
    }
    printf("Framebuffer cleaned up.\n");
}

void fb_clear(void) {
    if (fbp) {
        // 用 0 (黑色) 填充整个显存
        memset(fbp, 0, screensize);
    }
}

void fb_blit_lines(int x_offset, int y_offset, int width, int height, uint8_t **lines) {
    int y, x;

    if (!fbp) return;

    // 我们假设 Framebuffer 是 16bpp (uint16_t)
    // fbp 是 char* (byte pointer)
    
    // 遍历 NES 图像的每一行
    for (y = 0; y < height; y++) {
        // 1. 获取源数据行指针 (8-bit 调色板索引)
        uint8_t *src_line = lines[y];
        
        // 2. 计算目标行在显存中的起始地址
        // (y_offset + y) * line_length 得到目标行的起始字节
        // (x_offset * 2) 得到目标列的起始字节 (因为是 16bpp, 2 字节/像素)
        char *dest_line_start = fbp + (y + y_offset) * line_length + (x_offset * 2);

        // 3. 将该行转换为 16-bit 指针
        uint16_t *dest_line_ptr = (uint16_t *)dest_line_start;

        // 遍历该行的每一个像素
        for (x = 0; x < width; x++) {
            // 4. 从源数据获取 8-bit 索引
            uint8_t palette_index = src_line[x];
            
            // 5. 查找调色板，获取 16-bit RGB565 颜色
            uint16_t color = myPalette[palette_index];
            
            // 6. 将 16-bit 颜色写入显存
            dest_line_ptr[x] = color;
        }
    }
}
