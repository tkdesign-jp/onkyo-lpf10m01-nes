#include "input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <linux/input.h>

// --- 全局变量 ---
static int kbfd = -1; // 键盘的文件描述符
static uint8_t joypad_state = 0; // 模拟手柄的持久状态

// --- 按键映射 ---
// Bit 0 (A)
#define KEY_NES_A KEY_1
// Bit 1 (B)
#define KEY_NES_B KEY_2
// Bit 2 (Select)
#define KEY_NES_SELECT KEY_SPACE
// Bit 3 (Start)
#define KEY_NES_START KEY_ENTER
// Bit 4 (Up)
#define KEY_NES_UP KEY_W
// Bit 5 (Down)
#define KEY_NES_DOWN KEY_S
// Bit 6 (Left)
#define KEY_NES_LEFT KEY_A
// Bit 7 (Right)
#define KEY_NES_RIGHT KEY_D


/**
 * @brief 扫描 /dev/input/event* 目录，查找第一个
 * 报告自己是键盘的设备。
 */
static int find_keyboard_device(void) {
    DIR *dir;
    struct dirent *dp;
    char path[256];
    char name[256];

    if ((dir = opendir("/dev/input")) == NULL) {
        perror("错误: 无法打开 /dev/input 目录");
        return -1;
    }

    while ((dp = readdir(dir)) != NULL) {
        // 只查找 'eventX' 设备
        if (strncmp(dp->d_name, "event", 5) == 0) {
            snprintf(path, sizeof(path), "/dev/input/%s", dp->d_name);
            
            // 以非阻塞只读方式打开
            int fd = open(path, O_RDONLY | O_NONBLOCK);
            if (fd < 0) continue;

            // 获取设备名称
            if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) < 0) {
                close(fd);
                continue;
            }

            // if (strstr(name, "key") || strstr(name, "kbd") || strstr(name, "Key")) {
            printf("找到键盘设备: %s 位于 %s\n", name, path);
            closedir(dir);
            return fd; // 返回这个打开的文件描述符
            // }
            
            close(fd);
        }
    }
    
    closedir(dir);
    fprintf(stderr, "警告: 找不到键盘设备。\n");
    return -1;
}

void input_init(void) {
    kbfd = find_keyboard_device();
    if (kbfd == -1) {
        fprintf(stderr, "input_init: 初始化键盘失败。\n");
        return;
    }

    // 确保是非阻塞模式
    int flags = fcntl(kbfd, F_GETFL, 0);
    fcntl(kbfd, F_SETFL, flags | O_NONBLOCK);

    printf("键盘输入已初始化。\n");
}

void input_cleanup(void) {
    if (kbfd >= 0) {
        close(kbfd);
        kbfd = -1;
        printf("键盘输入已清理。\n");
    }
}

uint8_t input_read_joypad(void) {
    struct input_event ev;
    ssize_t n;

    if (kbfd == -1) {
        // 如果未初始化，返回上一次的状态
        return joypad_state;
    }

    // 读取内核缓冲区中所有挂起的事件，来更新我们的 joypad_state
    while ((n = read(kbfd, &ev, sizeof(ev))) > 0) {
        
        // 我们只关心按键事件 (按下 1, 弹起 0)
        if (ev.type == EV_KEY && (ev.value == 0 || ev.value == 1)) {
            
            int set_bit = (ev.value == 1); // 如果按下为 true, 弹起为 false
            
            switch (ev.code) {
                case KEY_NES_UP: // W
                    set_bit ? (joypad_state |= (1 << 4)) : (joypad_state &= ~(1 << 4));
                    break;
                case KEY_NES_DOWN: // S
                    set_bit ? (joypad_state |= (1 << 5)) : (joypad_state &= ~(1 << 5));
                    break;
                case KEY_NES_LEFT: // A
                    set_bit ? (joypad_state |= (1 << 6)) : (joypad_state &= ~(1 << 6));
                    break;
                case KEY_NES_RIGHT: // D
                    set_bit ? (joypad_state |= (1 << 7)) : (joypad_state &= ~(1 << 7));
                    break;
                
                case KEY_NES_A: // Tab
                    set_bit ? (joypad_state |= (1 << 0)) : (joypad_state &= ~(1 << 0));
                    break;
                case KEY_NES_B: // 1
                    set_bit ? (joypad_state |= (1 << 1)) : (joypad_state &= ~(1 << 1));
                    break;

                case KEY_NES_SELECT: // Space
                    set_bit ? (joypad_state |= (1 << 2)) : (joypad_state &= ~(1 << 2));
                    break;
                case KEY_NES_START: // Enter
                    set_bit ? (joypad_state |= (1 << 3)) : (joypad_state &= ~(1 << 3));
                    break;
            }
        }
    }
    
    // 读完所有事件后，返回当前最新的完整状态
    return joypad_state;
}

