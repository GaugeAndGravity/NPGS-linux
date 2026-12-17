# NPGS

[NPGS](https://github.com/baopinshui/NPGS) 是使用 Vulkan 与 GLSL 的天体模拟和黑洞可视化项目。本分支面向 Linux 原生 Wayland 桌面，使用 CMake + Ninja 构建。

## 核心能力

### 原版已有

- 克尔–纽曼时空光线追踪：旋转带电黑洞、内外视界、能层、奇环与最大延拓。
- 吸积盘、相对论喷流、引力透镜、多普勒频移、引力红移与热浪折射。
- 基于 Walker–Penrose 常数的偏振态演化。
- 绕转、自由与测地线相机，以及可交互的参数界面。

### 本 fork 新增

- 修正天空盒的红蓝移颜色：用基于 CIE 1931 黑体色温的 3D 查找表，避免恒星在频移后出现不自然的绿紫色带。
- 支持 RGB16 和 RGBA16 HDR 天空盒：PQ 编码保留亮星的强度差异，RGBA16 的 A 通道记录 Hα 星云亮度，支持单独计算谱线频移。
- 天空盒根据引力透镜变形后的采样范围选择 mipmap 级别，减少爱因斯坦环内的星空闪烁。
- 相比上游，体积合成、时域抗锯齿和 Bloom 在线性 HDR 空间计算，扩大了渲染管线的光照动态范围；最终经色调映射输出 SDR sRGB。

本 fork 的默认天空盒使用 [2MASS](https://irsa.ipac.caltech.edu/Missions/2mass.html) 和 Hα 巡天观测数据，通过 [GR-raytracing](https://gitea.phy-yingjie.wang/wyj/GR-raytracing) 制作。

![克尔黑洞、吸积盘与 2MASS HDR 天空盒的渲染截图](doc/images/hdr-skybox.png)

*相信即便被引力透镜扭曲了，各位也能一眼认出猎户座*

## 环境

- Linux、Wayland 会话、支持 Wayland 的 GLFW ≥ 3.4。
- Vulkan ≥ 1.4；同一队列族提供 graphics、compute 与 present。
- SDR surface：`R8G8B8A8_UNORM` 或 `B8G8R8A8_UNORM`，搭配 `SRGB_NONLINEAR`。
- CMake ≥ 3.28、Ninja、C++23 编译器与标准库、Vulkan 着色器工具。
- Fontconfig 与覆盖所用语言的系统字体，中文推荐 Noto CJK。

完整依赖及 Gentoo 安装命令见[构建与安装](doc/build.md)。

## 快速开始

在仓库根目录执行：

```sh
cmake --preset linux-release
cmake --build --preset linux-release
./build/release/bin/npgs
```

程序默认窗口请求为 1280×960，[界面语言](doc/usage.md#界面语言)跟随系统 locale。在主菜单选择“新的模拟”（`NEW SIMULATION`）→“开始模拟”（`ENTRY`）进入界面；可用 `T` 切换绕转与自由相机，按 `Esc` 退出。

吸积盘切换与显示参数见[使用指南](doc/usage.md#吸积盘与参数)。

## 文档

- [构建与安装](doc/build.md)：Gentoo 依赖、CMake presets、用户目录安装。
- [使用指南](doc/usage.md)：启动参数、菜单、键鼠操作、字体和资源路径。
- [资源与许可证](doc/licensing.md)：代码许可证、第三方资产与打包要求。
- [开发与测试](doc-dev/development.md)：源码结构、着色器构建、资源布局和测试维护。

## 许可证

代码许可证见 [GNU GPL v3](LICENSE)。第三方资产适用各自许可，分发前请查阅[资源与许可证](doc/licensing.md)。
