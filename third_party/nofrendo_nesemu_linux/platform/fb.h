#ifndef FB_H
#define FB_H

#include <stdint.h>

/**
 * @brief 初始化 Framebuffer 设备。
 * 打开 /dev/fb0, 获取屏幕信息, 并 mmap 显存。
 * * 替换 ili9341_init()
 */
void fb_init(void);

/**
 * @brief 清理 Framebuffer 资源。
 * unmap 显存并关闭文件描述符。
 */
void fb_cleanup(void);

/**
 * @brief 将整个屏幕清空 (刷黑)。
 *
 * 替换 ili9341_write_frame(..., NULL)
 */
void fb_clear(void);

/**
 * @brief 将 Nofrendo 图像“块传送”(blit) 到 Framebuffer。
 * * 这是你移植的核心。它会获取 8-bit 的调色板索引，
 * 使用全局的 'myPalette' 转换为 16-bit 颜色，
 * 并将其写入 mmap 的显存中。
 * * 替换 ili9341_write_frame(...)
 *
 * @param x_offset  在屏幕上开始绘制的 X 坐标 (用于居中)。
 * @param y_offset  在屏幕上开始绘制的 Y 坐标 (用于居中)。
 * @param width     NES 图像宽度 (256)。
 * @param height    NES 图像高度 (240)。
 * @param lines     一个指向行指针的数组 (uint8_t*[])，包含 8-bit 调色板索引。
 */
void fb_blit_lines(int x_offset, int y_offset, int width, int height, uint8_t **lines);

#endif // FB_H
