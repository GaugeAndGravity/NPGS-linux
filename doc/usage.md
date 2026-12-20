# 使用指南

[返回首页](../README.md) · [构建与安装](build.md)

## 启动与菜单

运行需要 Wayland 会话和支持 Vulkan 1.4 的显卡驱动。在桌面会话中启动：

```sh
./build/release/bin/npgs
```

默认窗口请求为 1280×960。在主菜单选择“新的模拟”（`NEW SIMULATION`）→“开始模拟”（`ENTRY`）进入主界面。窗口尺寸由 Wayland compositor 最终决定，平铺桌面可将 NPGS 窗口设为浮动以便自由缩放；Wayland `app_id` 为 `npgs`。

### 界面语言

启动时按 `LC_ALL` → `LC_MESSAGES` → `LANG` 取第一个非空值作为消息 locale。若不是 `C`、`C.UTF-8` 或 `POSIX`，非空的 `LANGUAGE` 可覆盖它；程序按冒号分隔的顺序选择首个支持的语言，例如 `LANGUAGE=ja:zh:en` 会选简体中文。

目前自动匹配 `zh`（简体中文）和 `en`（英语），忽略地区、编码和修饰符。未设置消息 locale、使用 `C` / `POSIX` 或找不到支持的语言时使用英语。游戏内仍可手动切换，包括风味版。

```sh
LC_ALL=zh_CN.UTF-8 LANGUAGE= ./build/release/bin/npgs
```

### 命令行参数

```sh
./build/release/bin/npgs --help
./build/release/bin/npgs --width 960 --height 720
```

| 参数 | 用途 |
| --- | --- |
| `--help` / `-h` | 显示帮助，保持纯命令行操作 |
| `--width N`、`--height N` | 请求窗口宽、高，取正整数 |
| `--fullscreen` | 全屏交互运行 |
| `--frames N` | 成功呈现 N 帧后退出，窗口模式；未指定的宽、高分别为 320、240 |
| `--smoke-resize` | 有限帧模式中测试窗口与 swapchain 缩放，配合 `--frames N` 且 N ≥ 4 |
| `--validation` | 启用已安装的 Khronos Vulkan validation layer |

带值参数使用空格分隔，例如 `--width 960`。退出码：`0` 为正常完成，`2` 为参数错误，`1` 为启动或渲染异常。

Gentoo 上可安装 `media-libs/vulkan-layers` 以使用 `--validation`。

## 吸积盘与参数

吸积盘内半径 `InterRadiusRs` 的默认值 `200` 会隐藏盘面。观察吸积盘时，先在参数界面调小内半径。

按 `O` 循环选择 `Assets/Textures/Disk/` 中的图片盘；循环结束恢复原有体积盘参数。

体积盘先将物理频移系数 $g$ 取幂，再对结果限幅：

| 界面控件 | 场景 JSON | 范围 / 默认 | 用途 |
| --- | --- | --- | --- |
| `DiskFrequencyShiftExponent` | `disk.frequency_shift_exponent` | `0–4` / `1` | `1` 保留限幅内的物理频移；`0` 关闭频移；介于 `0` 和 `1` 减弱反差，大于 `1` 增强反差。 |
| `DiskShiftMax` | `disk.shift_max` | `1–64` / `16` | 限制取幂后的频移系数；亮度与色度以同一个限幅结果为基准。 |

旧场景的 `disk.shift_max` 限制的是亮度倍率，新版限制的是频移系数。若想在默认频移指数 `1` 下保留原先开始限幅的位置，可把旧上限取原 `disk.redshift_intensity_exponent` 次根（旧指数须为正）；例如旧上限为 `16`、旧指数为 `4`，新上限可填 `2`。结果需在 `[1, 64]` 内，超出范围的场景会被拒绝。这只对应限幅开始的位置；新版亮度由黑体谱决定。

`RedShiftColorExponent` 和 `RedShiftIntensityExponent` 只作用于图片盘；场景里的 `disk.blackbody_intensity_exponent` 仅为兼容旧文件而保留。`PhotonRingColorTempBoost`（`render.photon_ring_color_temp_boost`）只改变体积盘光子环的色度；亮度另用 `PhotonRingBoost` 调节。

## 天空盒频移

程序分别对天空盒的恒星和 Hα 谱线计算频移，再将两路相加。Hα 移出可见波段时不贡献亮度。

## 键鼠操作

操作场景前先将焦点移出文本框；UI 捕获输入时，场景快捷键会让位于界面操作。

| 输入 | 行为 |
| --- | --- |
| `T` | 切换绕转 / 自由相机，适用于普通相机模式 |
| `W` / `S`、`A` / `D`（绕转） | 纵向、横向环绕 |
| 鼠标左键拖动 | 绕转相机环绕；自由相机转动视角 |
| 鼠标右键拖动（绕转） | 摆头 |
| 鼠标中键（绕转） | 平滑回正摆头 |
| `W` / `S`、`A` / `D`、`R` / `F`（自由） | 前后、左右、上下移动 |
| `Q` / `E`（自由） | 左右滚转 |
| `G` | 开关测地线模式，进入时自动切换自由相机 |
| `W S A D R F`（测地线） | 沿相机局部方向施加推力 |
| 滚轮 | 绕转模式调整轨道半径；自由模式调整移动速度；测地线模式调整推力 |
| `H` | 切换 UI 与鼠标显示 |
| `O` | 循环切换图片吸积盘 |
| `Ctrl` + `Alt` + `S` | 启动高分辨率批量截图，计算量较大 |
| `P` | 导出当前着色器参数 |
| `Esc` | 关闭窗口 |

按住 `Ctrl` 或 `Alt` 时，普通移动和滚转键让位于组合快捷键。桌面全局快捷键的优先级由 compositor 配置决定。

### 滚轮调整幅度

在主菜单的“设置”，或游戏内“管理 / 网络”终端的 `CUSTOM` 设置页中，使用“滚轮调整幅度 (%)”滑块或直接输入数值。范围为 0–100%，默认 20%，三个相机模式共享，修改实时生效；返回主菜单仍保留，重启程序后恢复默认值。

该百分比按 GLFW 滚轮单位计算，增大倍率为 `(1 + 百分比 / 100)^滚轮偏移`，反向使用倒数倍率，因此来回滚动可以恢复原值。设备与桌面设置可能使物理滚动一格产生非整数单位：例如一格为 1.5 单位时，20% 对应约 1.3145 倍，改为 5% 则约为 1.0759 倍。设为 0 可禁用场景中的滚轮调整，不影响 UI 列表滚动。

### 相机面板

在游戏内右上角的时间控件下方，点击“相机”可独立展开或收起面板。视场角和相机平滑也在这里调整；物理参数仍在“管理 / 网络”终端的 `CUSTOM` 设置页。

- **曝光倍数**控制场景亮度，默认 `1`，不影响 UI 亮度。向左或向右按住滑条会持续调暗或调亮，松手后滑块回中；也可以直接输入数值。
- **泛光倍数**控制亮物周围的光晕强度。默认 `1`，设为 `0` 可关闭泛光，最大为 `4`。SDR 和 HDR 都可调整。
- **显示**只列出启动时检测到的 `SDR`、`scRGB` 和 `HDR10` 选项。启动时优先使用 `scRGB`，其次是 `HDR10`，最后是 `SDR`。两种 HDR 都可用时，可直接切换。更改系统 HDR 设置后，请重新启动 NPGS。

#### 不同桌面的 HDR 显示

即使曝光不变，切换 `scRGB` 和 `HDR10` 也可能改变屏幕上的亮度和亮晕。下表描述各模式可用时的屏幕显示行为，以所列桌面版本开启 HDR、使用 Mesa 26.2.7 或 26.3.0 为例。

| 桌面或合成器 | scRGB | HDR10 |
| --- | --- | --- |
| [Hyprland 0.57.2](https://github.com/hyprwm/Hyprland/blob/v0.57.2/src/render/Renderer.cpp#L2177-L2208) | 原亮度 | 曲线压缩、峰值截断 |
| [KDE Plasma 6.7（KWin）](https://github.com/KDE/kwin/blob/c1f623739f4e819d291b1ddda50d5a57674a54f5/src/core/colorpipeline.cpp#L41-L94) | 整体缩放、峰值截断 | 整体缩放、曲线压缩、峰值截断 |
| [GNOME 50（Mutter）](https://github.com/GNOME/mutter/blob/95b1e7cf4d6055387f9e3251340b2189c8623273/clutter/clutter/clutter-color-state-params.c#L563-L585) | 整体缩放 | 原亮度 |
| [Sway 1.12（wlroots 0.20）](https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/0.20.0/types/scene/wlr_scene.c#L1526-1548) | 整体缩放 | 原亮度 |

**原亮度**指合成器在默认设置下基本保留应用提交的亮度。**整体缩放**指按桌面参考白调整整幅画面，暗部和亮部都按同一比例变化；参考白相同时无需缩放。**曲线压缩**是否触发取决于内容声明的峰值、显示输出峰值和桌面设置；触发后，输出峰值以下也有一段亮度会被压低，具体范围由曲线决定。**峰值截断**将仍超出输出峰值的亮部限制在上限。

使用 [Mesa 26.2.7](https://gitlab.freedesktop.org/mesa/mesa/-/blob/mesa-26.2.7/src/vulkan/wsi/wsi_common_wayland.c#L1142-1156) 或 [26.3.0](https://gitlab.freedesktop.org/mesa/mesa/-/blob/mesa-26.3.0/src/vulkan/wsi/wsi_common_wayland.c#L1158-1174) 时，上述 GNOME 和 Sway 版本通常提供 HDR10，不提供 scRGB。

### 测地线位置命令

在 UI 命令输入区域使用：

```text
/tp x y z t vx vy vz
```

七个数值用于在测地线模式下设置位置、坐标时间与空间四速度分量。时间分量按 ingoing Kerr–Schild 坐标约定求解。

## 字体

程序通过 Fontconfig 匹配 `sans-serif regular` 主字体，实际文件由系统字体配置决定。中文与 UI 符号的缺字由 Fontconfig 排序得到的系统字体补齐。中文推荐安装 Noto CJK：Gentoo 为 `media-fonts/noto-cjk`，Debian / Ubuntu 为 `fonts-noto-cjk`，Fedora 为 `google-noto-sans-cjk-fonts`，Arch Linux 为 `noto-fonts-cjk`。

Dear ImGui 使用官方动态字体机制按需加载字形，由官方 Vulkan backend 处理纹理创建、更新与退休。栅格密度随实际 framebuffer scale 调整，字符覆盖取决于已安装的字体。

如需指定主字体，可设置 `NPGS_FONT` 为可读 TTF / OTF / TTC 文件的绝对路径，系统缺字 fallback 继续生效：

```sh
NPGS_FONT="$HOME/.local/share/fonts/MyFont.ttf" ./build/release/bin/npgs
```

显式指定 TTC 文件时使用 face 0；系统自动匹配保留 Fontconfig 选择的 face index。

## 资源与用户文件

构建树和安装树均使用 `bin/npgs` 与 `share/npgs/Assets/` 的相对布局。`NPGS_ASSET_DIR` 可覆盖资源根目录，值为已有 `Assets` 目录的绝对路径：

```sh
NPGS_ASSET_DIR="$HOME/.local/share/npgs/Assets" ./build/release/bin/npgs
```

请用与可执行文件对应的同一次构建或安装生成的完整 `Assets` 树作为自定义资源目录的基础。其中既有 `Shaders/` 下的 SPIR-V，也有 `Textures/` 下的天空频移表、Hα 谱线表和黑体色度、亮度表；升级时只替换 SPIR-V 不够。

默认背景 `Textures/Universe0Skybox/` 使用含 2MASS 和 Hα 巡天数据的 HDR 面图，详见[数据来源与授权](licensing.md#默认-hdr-天空盒)。升级已有资源目录时，整目录替换旧天空盒，避免同一面同时存在 JPEG 和 PNG。

替换天空盒时，每个目录须提供同尺寸的六张正方形面图：`PosX`、`NegX`、`PosY`、`NegY`、`PosZ`、`NegZ`。RGB8 PNG/JPEG 沿用 sRGB。HDR 天空盒的六张面图都必须是 RGB16 或 RGBA16 PNG。RGB 使用 BT.2020 原色，存不含 Hα 谱线的场景颜色；RGBA16 的 A 单独存 Hα 发射星云的绝对 CIE $Y$，与 RGB 使用同一亮度标尺。A 不用于透明度或亮度比例，也不受恒星亮度限制。没有 Hα 的像素将 A 写为 `0`；RGB16 和 SDR 天空盒也按无 Hα 处理。

HDR 图的各通道都使用 SMPTE ST 2084（PQ）编码。程序根据 PNG 的位深和颜色类型选择解码方式，不读取色彩配置；码值 `0` 对应场景线性值 `0`，`65535` 对应 `10000`。导出时，先将场景线性 RGB 转到线性 BT.2020，再将各通道（包括单独的 Hα $Y$）的线性值限制在 `[0, 10000]`、除以 `10000`，应用 ST 2084 的反 EOTF 并量化为 16 位整数。此前用 sRGB 原色导出的 HDR PNG 须重新导出。

| 文件 | 默认位置 |
| --- | --- |
| 截图 | `${XDG_STATE_HOME:-$HOME/.local/state}/npgs/Screenshot_Batch_时间戳/` |
| 参数导出 | `${XDG_STATE_HOME:-$HOME/.local/state}/npgs/ShaderArgs_帧号.json` |
| 着色器缓存 | `${XDG_CACHE_HOME:-$HOME/.cache}/npgs/Shaders/` |

显式设置的 XDG 目录需为绝对路径。

批量截图会为各取景任务重新渲染 `3840×2160` 场景并保存为 `.hdr`（Radiance RGBE）。图像记录场景线性颜色，不应用 Bloom、相机曝光或屏幕输出转换。文件不声明原色，读取时应按**线性 sRGB / D65** 解读 RGB 数值。RGBE 无法存储负分量：含负 RGB 分量的像素在 CIE $Y>0$ 时沿等亮度方向向灰色压缩，在 $Y\le0$ 时写为黑色。

`1.0` 不是导出上限。大于 `1.0` 的场景线性分量不会单独触发压缩，但同一像素有负分量时会随整个像素一起映射。这些值不表示 PQ 码值或显示器亮度。

## 常见问题

- **GLFW 初始化失败**：核对当前 Wayland 会话、`WAYLAND_DISPLAY`、`XDG_RUNTIME_DIR`，以及 GLFW 的 Wayland 后端。
- **Vulkan 设备或格式不可用**：先确认正在使用 Wayland 会话，并已安装支持 Vulkan 1.4 的显卡驱动。Gentoo 上使用 Mesa 时启用 `media-libs/mesa[vulkan]` 并配置对应的 `VIDEO_CARDS`；使用 NVIDIA 专有驱动时安装与内核模块匹配的 `x11-drivers/nvidia-drivers`。如果仍无法启动，反馈时请附上启动日志。
- **资源加载失败**：核对 `share/npgs/Assets/` 布局与 `NPGS_ASSET_DIR`。重新构建或安装后，用对应的完整 `Assets` 树更新自定义资源目录。
- **中文或符号缺字**：安装相应语言字体，或用 `NPGS_FONT` 选择覆盖所需字符的字体。
- **图片盘不可见**：调小内半径（默认 200），再用 `O` 选择图片盘。
