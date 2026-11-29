# NES Emulator for Linux Framebuffer

![Game](doc/221fe2efd04c61748513615294d318b1_720.png)

![Menu](doc/286d2456dc32cdd250bdbd0c52c22241_720.png)

## Project Overview
This project is based on [esp32-nesemu](https://github.com/espressif/esp32-nesemu), using the `nofrendo` NES emulator core.  
It provides a complete adaptation of video output and input interaction for embedded Linux devices running lightweight kernels, enabling smooth gameplay through the Linux framebuffer.

## Key Porting Features
* Fully ported the `nofrendo` emulator core, fixing its internal memory leak issue that occurred when the scanline count exceeded 224.
* Adapted the video output to standard `framebuffer` devices, requiring no display driver modifications.  
  The default resolution is **320x480**, and it can be changed by editing `screen_width` and `screen_height` definitions in `platform/osd_linux.c`.
* Input handling is mapped to standard `/dev/input/event*` devices, supporting USB keyboards and gamepads.  
  The default key mapping is:
  * **W, A, S, D** : Directional keys  
  * **Space** : Select  
  * **Enter** : Start  
  * **Tab** : A button  
  * **Number key 1** : B button  

  You can modify key bindings in `platform/input.c`:
  ```c
    // Bit 0 (A)
    #define KEY_NES_A KEY_TAB
    // Bit 1 (B)
    #define KEY_NES_B KEY_1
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
  ```

* The test platform (Rockchip RV1103) does not support DAC or I2S output, so audio support has not yet been implemented or tested.

## Build Instructions

The project uses **CMake** as its build system.
You can build it either **natively** or via **cross-compilation**.

### 1. Native Build

In the project root directory:

```sh
cmake -B build
cmake --build build -j$(nproc)
./build/bin/nesemu
```

### 2. Cross Compilation

First, specify a cross-compilation toolchain.
An example configuration file for the **RV1103** platform is provided at `toolchain/arm-rv1103-toolchain.cmake`.

```ini
# === Luckfox Pico / RV1103 Cross-Compilation Toolchain Configuration ===

# Target system
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Toolchain root path
set(TOOLCHAIN_PATH "/home/miku/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf" CACHE PATH "Toolchain path")

# Toolchain prefix
set(TOOLCHAIN_PREFIX "arm-rockchip830-linux-uclibcgnueabihf")

# Compilers
set(CMAKE_C_COMPILER   ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-g++)
set(CMAKE_AR           ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-ar)
set(CMAKE_RANLIB       ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-ranlib)
set(CMAKE_LINKER       ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-ld)

# === Sysroot Configuration ===
set(CMAKE_SYSROOT "${TOOLCHAIN_PATH}/${TOOLCHAIN_PREFIX}/sysroot")

# Flags
set(CMAKE_C_FLAGS   "--sysroot=${CMAKE_SYSROOT} -I${CMAKE_SYSROOT}/usr/include")
set(CMAKE_CXX_FLAGS "--sysroot=${CMAKE_SYSROOT} -I${CMAKE_SYSROOT}/usr/include")
set(CMAKE_EXE_LINKER_FLAGS "--sysroot=${CMAKE_SYSROOT} -L${CMAKE_SYSROOT}/usr/lib -L${CMAKE_SYSROOT}/lib")

# pkg-config path
set(ENV{PKG_CONFIG_PATH} "${CMAKE_SYSROOT}/usr/lib/pkgconfig:${CMAKE_SYSROOT}/usr/share/pkgconfig")

# Display information
message(STATUS "Cross toolchain path: ${TOOLCHAIN_PATH}")
message(STATUS "Sysroot: ${CMAKE_SYSROOT}")
message(STATUS "Compiler: ${CMAKE_C_COMPILER}")
```

Then run:

```sh
cmake -B build \
    -DCMAKE_TOOLCHAIN_FILE=toolchain/arm-rv1103-toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release

cmake --build build -j$(nproc)
```

After compilation, the executable will be generated in `build/bin`.
You can copy it to your embedded board and run it directly.

## Hardware Setup and Execution

Since the emulator uses generic Linux drivers, hardware connections depend on your kernel configuration.
You’ll need:

* A color display (connected via SPI or RGB parallel interface)
* A keyboard or input device with at least 9 buttons (you can simulate input using `uinput`)

On the target board:

```sh
# If running for the first time
chmod +x nesemu

# Run a game
nesemu your_game.nes
```

## TODOs & Known Issues

1. Some large or modified (e.g. translated) ROMs may not run properly due to limitations in the original emulator core. This will be addressed in future updates.
2. Audio output (DAC/I2S) support is planned but pending hardware verification.

# NES Emulator for Linux framebuffer

![Game](doc/221fe2efd04c61748513615294d318b1_720.png)

![Menu](doc/286d2456dc32cdd250bdbd0c52c22241_720.png)

## 项目简介
这个项目基于 [esp32-nesemu](https://github.com/espressif/esp32-nesemu) ，使用`nofrendo`模拟器内核，将视频、按键交互做了完美移植，支持在轻量Linux内核的嵌入式设备上运行。

## 主要移植特性
* 完整移植了`nofrendo`模拟器内核，且解决了其在扫描线（scanline）大于224行时出现的自身内存泄漏问题。
* 将显示逻辑适配到`framebuffer`显示输出设备，无需特定适配屏幕驱动。默认屏幕分辨率320*480，可通过修改`platform/osd_linux.c`中`screen_width`与`screen_height`的定义来适配不同分辨率
* 将输入映射到标准`/dev/input/event*`设备，可以适配USB键盘 / 手柄，按键对应关系如下：
  * **W, A, S, D** : 方向键
  * **Space** : 选择键
  * **Enter** : 确认键
  * **Tab** : A键
  * **数字键 1** ：B键
  这部分按键定义可在`platform/input.c`修改。
  ```c
    // Bit 0 (A)
    #define KEY_NES_A KEY_TAB
    // Bit 1 (B)
    #define KEY_NES_B KEY_1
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
  ```
* 因为笔者的测试芯片（Rockchip RV1103）不支持 DAC 和 I2S 输出，因此暂未对音频部分进行适配和测试。

## 编译方法
项目使用`CMake`进行管理，在本地编译和交叉编译两种方式下，有两种不同的执行方式：

1. **本地编译**
在项目目录下，执行：
```sh
cmake -B build
cmake --build build -j$(nproc)
./build/bin/nesemu
```

2. **交叉编译**
首先，需要指定一个交叉编译工具链，我已经将 RV1103 的配置文件放在了`toolchain/arm-rv1103-toolchain.cmake`。需要指定以下内容与路径（需根据你的架构和工具链进行微调）：

```ini
# === Luckfox Pico / RV1103 交叉编译工具链配置 ===

# 目标系统
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

# 工具链根路径
set(TOOLCHAIN_PATH "/home/miku/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf" CACHE PATH "Toolchain path")

# 工具链前缀
set(TOOLCHAIN_PREFIX "arm-rockchip830-linux-uclibcgnueabihf")

# 编译器
set(CMAKE_C_COMPILER   ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-g++)
set(CMAKE_AR           ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-ar)
set(CMAKE_RANLIB       ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-ranlib)
set(CMAKE_LINKER       ${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}-ld)

# === 正确的 Sysroot 路径 ===
set(CMAKE_SYSROOT "${TOOLCHAIN_PATH}/${TOOLCHAIN_PREFIX}/sysroot")

# Flags
set(CMAKE_C_FLAGS   "--sysroot=${CMAKE_SYSROOT} -I${CMAKE_SYSROOT}/usr/include")
set(CMAKE_CXX_FLAGS "--sysroot=${CMAKE_SYSROOT} -I${CMAKE_SYSROOT}/usr/include")
set(CMAKE_EXE_LINKER_FLAGS "--sysroot=${CMAKE_SYSROOT} -L${CMAKE_SYSROOT}/usr/lib -L${CMAKE_SYSROOT}/lib")

# pkg-config 路径
set(ENV{PKG_CONFIG_PATH} "${CMAKE_SYSROOT}/usr/lib/pkgconfig:${CMAKE_SYSROOT}/usr/share/pkgconfig")

# 显示信息
message(STATUS "Cross toolchain path: ${TOOLCHAIN_PATH}")
message(STATUS "Sysroot: ${CMAKE_SYSROOT}")
message(STATUS "Compiler: ${CMAKE_C_COMPILER}")

```

然后，执行：
```sh
cmake -B build \
    -DCMAKE_TOOLCHAIN_FILE=toolchain/arm-rv1103-toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release

cmake --build build -j$(nproc)
```

完成配置和编译。可执行文件在`build/bin`下，可拷贝到开发板运行。

## 硬件连接和运行
由于使用通用驱动程序，硬件连接取决于内核的设置。你需要连接彩色显示屏（一般连接到 SPI 总线或 RGB 并行接口）、一个支持 9 个以上按键的键盘设备（可通过`uinput`进行从其他协议到输入设备的模拟）。

在开发板执行：
```sh
# 如果是首次使用
chmod +x nesemu

# 运行游戏
nesemu your_game.nes
```
即可运行游戏。

## 修复计划 & 已知问题
1. 已知部分使用大型 mapping 或汉化版的 ROM 无法运行，这是模拟器内核的支持不足所致，后续将进行持续更新和修复。
2. 考虑对 DAC / I2S 增加音频输出支持（待测试）
