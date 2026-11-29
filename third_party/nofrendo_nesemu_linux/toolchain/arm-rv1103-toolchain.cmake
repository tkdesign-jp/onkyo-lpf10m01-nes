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
