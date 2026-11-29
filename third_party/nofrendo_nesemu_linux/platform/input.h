#ifndef INPUT_H
#define INPUT_H

#include <stdint.h>

/**
 * @brief 初始化键盘输入系统。
 * 扫描 /dev/input/event* 来查找一个键盘设备，并以非阻塞模式打开它。
 * * 替换 psxcontrollerInit()
 */
void input_init(void);

/**
 * @brief 清理键盘输入系统资源。
 * 关闭键盘设备的文件描述符。
 */
void input_cleanup(void);

/**
 * @brief 以非阻塞方式读取当前的键盘状态。
 * 这个函数会读取所有挂起的键盘事件，并更新一个持久的状态掩码。
 * * 替换 psxReadInput()
 *
 * @return 一个 8 位的位掩码 (bitmask)，代表 NES 手柄的状态:
 * Bit 0 (A): Tab 键
 * Bit 1 (B): '1' 键
 * Bit 2 (Select): Space (空格)
 * Bit 3 (Start): Enter (回车)
 * Bit 4 (Up): W
 * Bit 5 (Down): S
 * Bit 6 (Left): A
 * Bit 7 (Right): D
 */
uint8_t input_read_joypad(void);

#endif // INPUT_H

