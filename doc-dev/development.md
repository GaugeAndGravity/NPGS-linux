# 开发与测试

[返回首页](../README.md) · [用户构建指南](../doc/build.md)

## 源码结构

| 路径 | 职责 |
| --- | --- |
| `NPGS/Sources/Program/` | CLI、应用生命周期、主渲染流程与 Uniform 数据结构 |
| `NPGS/Sources/Engine/Core/Runtime/` | 资源加载、Vulkan 对象、管线与线程运行时 |
| `NPGS/Sources/Engine/Core/System/` | 天体生成、相机、UI 与翻译 |
| `NPGS/Sources/Engine/Shaders/` | GLSL stage、共享物理代码与 include |
| `NPGS/Assets/` | UI、翻译、纹理和数据表 |
| `cmake/` | 依赖检测、资源部署、着色器规则与检查 |
| `tests/` | CPU 回归、资源 / SPIR-V / CLI 检查和 Wayland 测试 |
| `benchmarks/scenes/` | 静态渲染性能测量的基准场景 |

应用由 GLFW 创建原生 Wayland 窗口，使用 Vulkan 1.4 渲染。主管线采用 KN 预通道、合成、Bloom 与混合；共享 offscreen 资源通过前帧 fence 等待串行复用。

UI 采用同版 Dear ImGui docking core 与官方 GLFW / Vulkan backend。Fontconfig 匹配 `sans-serif regular` 主字体，并从排序结果选择补齐中文与 UI 符号的 fallback 字体；字体源通过官方 `MergeMode` 合并，字形与纹理使用官方动态接口，显示比例来自 framebuffer scale。

自动匹配保留 TTC face index；`NPGS_FONT` 绝对文件覆盖主字体，TTC 使用 face 0，系统 fallback 继续参与补字。用户接口见[字体说明](../doc/usage.md#字体)。

## 日常构建

```sh
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

`build/debug/compile_commands.json` 可用于 clangd 等工具。Release preset 为 `linux-release`，产物位于 `build/release/`。

常用配置：

| 变量 | 默认值 | 用途 |
| --- | --- | --- |
| `NPGS_BUILD_APPLICATION` | `ON` | 构建应用；设为 `OFF` 可进行资源与着色器构建 |
| `NPGS_FETCH_MISSING_DEPENDENCIES` | `ON` | 获取缺失的固定版本源码依赖 |
| `NPGS_USE_PCH` | `ON` | 使用预编译头 |
| `BUILD_TESTING` | `ON` | 配置 CTest |
| `NPGS_TEST_WAYLAND` | `OFF` | 将真实窗口与缩放测试加入 CTest |

依赖版本与源码摘要由 [`NpgsDependencies.cmake`](../cmake/NpgsDependencies.cmake) 管理。升级 Dear ImGui 时，应同步 core 与两个 backend，并维护动态字体协议回归。

## GLSL 与 SPIR-V

[`NpgsResources.cmake`](../cmake/NpgsResources.cmake) 将 GLSL 编译纳入 Ninja 增量构建，目标环境为 Vulkan 1.4，include 依赖通过 depfile 追踪。宏变体与输出名来自 [`CompileShaders.cfg`](../NPGS/Tools/ShaderCompiler/CompileShaders.cfg)。

当前 KN 主管线使用：

- `ScreenQuad.vert.spv`
- `BlackHole_prepass.frag.spv`
- `BlackHole_composite.frag.spv`
- `PreBloom.comp.spv`
- `GaussBlur.comp.spv`
- `ColorBlend.frag.spv`
- `HdrPreview.frag.spv`（HDR 模式下生成 UI 背景模糊用的 SDR 预览）
- `HdrPresent.frag.spv`（HDR 模式下合成场景和 UI，并输出 scRGB 或 HDR10）

`PreBloom` 与 `GaussBlur` 是 `Bloom.comp.glsl` 的宏变体。共享 `.glsl` 作为 include 依赖；stage 构建范围由 CMake 的 stage 列表和过滤规则决定。

批量 `.hdr` 截图使用 `BlackHole_composite.frag.glsl` 的全分辨率变体，直接进行光线追踪，只保留场景合成、历史累积和读回。

单独构建着色器，或使用资源 preset：

```sh
cmake --build build/debug --target npgs_shaders
cmake --preset linux-resources
cmake --build --preset linux-resources
ctest --preset linux-resources
```

修改 Uniform 时，同步更新 [`DataStructures.h`](../NPGS/Sources/Program/DataStructures.h)、GLSL block 与相关静态断言；修改 descriptor 或宏变体时，核对优化后 SPIR-V 反射信息。

检查截图变体时，对 `build/resources/share/npgs/Assets/Shaders/` 中的 `BlackHole_composite_capture.frag.spv` 和 `BlackHole_composite_capture_manual_luminance.frag.spv` 分别运行 `spirv-dis`，按同一 ID 配对 `DescriptorSet` 和 `Binding`。与对应的普通合成变体对照，描述符集合应只少预通道的 `(1, 7)` 和 `(1, 8)`，保留历史缓冲 `(1, 0)`。

## 资源布局

`npgs_resources` 部署运行资源，`npgs_shaders` 生成着色器；应用依赖这两个目标。构建树与安装树采用相同布局：

```text
bin/npgs
share/npgs/Assets/
```

生成的 `npgs-resource-manifest.txt` 以 `share/npgs/` 为根记录文件。新增资源时，保持构建、manifest、安装规则与 [`CheckResources.cmake`](../cmake/CheckResources.cmake) 一致，并核对[资源授权](../doc/licensing.md)。

运行资源按可执行文件位置发现，`NPGS_ASSET_DIR` 作为显式绝对路径覆盖。可写的导出与缓存使用 XDG 目录，详见[使用指南](../doc/usage.md#资源与用户文件)。

### 场景颜色

场景采用 [W3C CSS Color 4 的线性 sRGB 与 XYZ D65 转换矩阵](https://www.w3.org/TR/css-color-4/#color-conversion-code)，允许负分量表示超出 sRGB 色域的颜色。CIE $Y$ 权重是正向矩阵的第二行 $(87098/409605,\ 175762/245763,\ 12673/175545)$，与天空盒制作所用的亮度定义一致。着色器共用 [`LinearSrgb.glsl`](../NPGS/Sources/Engine/Shaders/Common/LinearSrgb.glsl) 的正向矩阵和权重；LUT 生成器的 `LUMA` 和 `XYZ_TO_RGB`、以及 `Application.cpp` 截图导出的 `LumaWeights` 与之配套。

光谱 LUT、体积预通道、场景与历史合成，以及 Bloom 都保留有符号 RGB；中间 FP16 写回使用对称的有限值范围。盘和喷流的饱和度以等 CIE $Y$ 的灰色为中心缩放色度。

曝光乘在叠加 Bloom 后的场景线性值上。SDR 输出沿等 $Y$ 的方向将带负分量的颜色向灰色压缩，直到最小分量为零；逐通道衰减等模型产生的非正 $Y$ 在 SDR 出口以黑色表示。非负颜色直接进入原有的亮度曲线、调色和 sRGB 编码。

HDR 使用有符号 FP16 场景缓冲。scRGB 写入曝光后的场景线性 RGB，以 `203 nit` 为场景参考白（`1 scRGB = 80 nit`）。HDR10 写入未曝光的场景线性 RGB，在最终合成时才施加曝光，避免曝光把有符号 sRGB 分量提前推到 FP16 上限、影响随后的 BT.2020 转换。ImGui 先绘制到透明的 SDR 格式附件，再将预乘 UI 数值还原并解码到线性光，以 `203 nit` 为 UI 白和场景合成。scRGB 直接提交合成后的有符号线性值；HDR10 转到 BT.2020 后，逐通道限制到 PQ 的可编码范围 `0–10000 nit`，最后编码 ST 2084。HDR 的 UI 背景模糊从应用曝光后的半分辨率 SDR 预览开始。

#### 曝光数值范围

`ColorBlend.frag.glsl` 的 `BicubicTexture` 在每轴上把四个三次权重合为两组。对于传入 `Cubic` 的 $x\in[-0.5,0.5]$，两组权重分别为 $(5-3x-3x^2+2x^3)/6$ 和 $(1+3x+3x^2-2x^3)/6$，均为非负且和为 1。因此两轴对四个线性采样结果的混合不放大单通道的最大绝对值。

`GetBloom` 的八级权重之和为 $9.8$，最大加回强度为 $0.08\times4$。场景和 Bloom 纹理均为 FP16，曝光前单通道的绝对值上界为 $65504(1+9.8\times0.08\times4)<2^{20}$。曝光上限 $2^{60}$ 使 SDR 曲线的 $1.5$ 次幂输入小于 $2^{80}$，幂运算结果小于 $2^{120}$，在 FP32 有限范围内。变更采样、重建权重、最大加回强度或 SDR 幂次时，需重新核对这个界。

### Wayland 输出格式协商

设备使用同时支持 graphics、compute 和 present 的队列族。按实际启用的 `VK_EXT_swapchain_colorspace` 和 surface 能力，依次尝试 scRGB（`R16G16B16A16_SFLOAT` + `EXTENDED_SRGB_LINEAR_EXT`）、HDR10（`A2B10G10R10_UNORM_PACK32` 或 `A2R10G10B10_UNORM_PACK32` + `HDR10_ST2084_EXT`）、SDR（`R8G8B8A8_UNORM` 或 `B8G8R8A8_UNORM` + `SRGB_NONLINEAR`）。未启用扩展时只协商 SDR。

surface 枚举的格式对只是候选。SDR 交换链图像须能接收拷贝并混合绘制 UI；离屏场景须能作为拷贝和线性 blit 的来源。HDR 直接绘制到交换链，离屏 FP16 场景须支持线性采样，以生成 UI 背景预览。HDR 的 UI 附件须支持颜色混合和采样；优先共用可用的 SDR 格式，否则检查 `R8G8B8A8_UNORM`。这些模式特有的能力在交换链协商时筛选，未通过的格式不会成为输出选项。UI 背景模糊等共用资源仍在渲染初始化时检查；共用资源无法建立时直接报错，切换输出格式无法解决。

同一轮协商可保留多个 HDR 创建候选；SDR 只保留第一个通过能力筛选的格式。首次创建交换链返回 `eErrorInitializationFailed` 或 `eErrorFormatNotSupported` 时尝试下一个候选；遇到 `eNotReady` 或 `eErrorOutOfDateKHR` 时，等待后重新协商。首次成功安装交换链时发布已安装及尚未试建的格式，不再列出启动时已被拒绝的候选。切换到 HDR10 时，如果一个打包格式被拒绝，继续尝试通过筛选的另一个 HDR10 打包格式；不会自动切换到另一色彩空间。HDR 的最终合成管线随已安装的交换链格式重建。

### 批量截图

批量截图使用历史缓冲进行多帧累积，直接从最后一帧的合成附件读回 Bloom 前的场景线性值。写入 Radiance RGBE 前，含负分量且 $Y>0$ 的像素使用相同的等 $Y$ 色域映射；含负分量且 $Y\le0$ 的像素写为黑色。非负像素直接编码，`1.0` 不构成分量上限。

### 天空频移 LUT

`Textures/SkyFrequencyLut.rgba16f` 的[生成器](../NPGS/Tools/SkyFrequencyLut/generate.py)与下文的黑体 LUT 共用真空波长版 CIE 1931 2° 表。黑体分支先把输入色度投影到由普朗克谱积分得到的 CIE 1960 轨迹，再对移频后的 $gT$ 直接积分，沿新色温的轨迹法线保留色偏。若搬运后的色偏使 $X$ 或 $Z$ 为负，烘焙时将对应 XYZ 分量裁到零，保持 $Y=1$，再转为有符号线性 sRGB。这个限幅只约束 XYZ 非负。极低温时移出公共指数因子，并细分积分区间以解析集中在长波端的谱。该分支的可见亮度增益为 $Y(gT)/Y(T)$ 。

三波长分支以 645、530、460 nm 的真空谱线 CIE XYZ 响应为列，解出合成输入 XYZ 的谱线强度。复核波长、CIE 表或网格的变更时，将 CIE 1960 $uv$ 平面上的 sRGB 三角形与矩形 $[-\Delta u,\Delta u]\times[-\Delta v,\Delta v]$ 做闵可夫斯基和，其中 $\Delta u$、$\Delta v$ 是两轴的网格间距。用烘焙所用的同一张真空 CIE 表，检查扩展区域内（含边界）的每个 $Y=1$ 网格节点的三个原始权重均为非负。这一区域覆盖 sRGB 输入三线性采样所需的所有色度邻点。BT.2020 扩展到代理谱线三角形之外时，烘焙将负谱线强度裁为零；移频使用该非负代理谱，不能精确重建这些输入色度。

移频保持各谱线强度，在同一张 CIE 表内按 $\lambda/g$ 插值，表外响应为零。移频色度直接取合成谱的色度，亮度增益为 $g^4$ 乘以移频后与移频前的合成谱 CIE $Y$ 之比，后者以实际采用的非负强度计算。所有有效谱线移出波段时增益为零。两分支在 $0.02<|D_{uv}|<0.08$ 之间平滑过渡，混合的是各自乘上增益后的有符号线性 RGB。

文件没有头部，是一层 mip 的小端 `RGBA16F` 体积纹理，尺寸为 `128×128×65`，按 X、Y、Z 从快到慢排列。RGB 存归一到 $Y=1$ 的有符号线性 sRGB；A 存 $\log_2(1+G)$ ，其中 $G$ 是混合后的总可见亮度增益。增益量化为零的体素四通道全为零。中心切片 $g=1$ 存对应体素的原色与 $A=1$ ；网格点之间的色度由插值得到。

X、Y 轴分别在 $u\in[0.05,0.56]$ 、 $v\in[0.08,0.40]$ 内等距取点，覆盖 BT.2020 原色在 CIE 1960 $uv$ 平面构成的三角形；Z 轴映射带符号的 $\log_2 g$ 。默认 $g\in[1/1.5,1.5]$ 在 $\log_2 g$ 上等距，外侧各有 8 层，按 $|\log_2 g|$ 的等比序列延伸至 $2^{-14}$ 和 $2^{14}$ 。着色器的 [`ShiftSkyColor`](../NPGS/Sources/Engine/Shaders/BlackHole_common.glsl) 将坐标映射到体素中心并在边缘夹取，只做一次三线性采样。采样后的 RGB 重新归一到 $Y=1$ ，使零增益体素不会稀释插值色度；输出乘一次解码后的 $G$ 和输入 $Y$ 。背景亮度控件保留原有标度，频移上限仍由 `BackShiftMax` 控制。维护时需同步生成器、[应用端 `SkyFrequencyLut` 的纹理尺寸和采样器](../NPGS/Sources/Program/Application.cpp)以及着色器坐标映射；加载器仅能据文件长度核对体素数和大小。

HDR 天空盒以 BT.2020 PQ 存不含 Hα 的 RGB，A 是同一 PQ 亮度标尺下的 Hα 绝对 CIE $Y$。上传和生成 mip 前，先解码 PQ，再将 RGB 从线性 BT.2020 转成有符号线性 sRGB，最后将四个通道量化为 FP16。合成时用前景累计不透明度 $\alpha$ 得到标量透过率 $1-\alpha$，与天空盒 A 相乘后再乘到移频谱线的 RGB 上，保持谱线色度。RGB 路沿用逐通道衰减和负能量背景的风格化反色，处理后的两路结果相加。A 为零时跳过谱线 LUT；谱线移出可见波段后，只剩 RGB 路的频移结果。

[`Textures/HAlphaLut.rgba16f` 的生成器](../NPGS/Tools/SkyFrequencyLut/generate_halpha.py)使用同一张真空波长 CIE 表。以 $\lambda_0=656.46\,\mathrm{nm}$ 为线心，取观测波长 $\lambda=\lambda_0/g$；单色近似下，积分谱线强度随 $g^4$ 变化，可见亮度增益为 $g^4\,\overline y(\lambda)/\overline y(\lambda_0)$。生成时将 CIE XYZ 转为有符号线性 sRGB，再乘以 $g^4/\overline y(\lambda_0)$。成品为从 359 到 831 nm 等距取样的 1024 项小端 RGBA16F，A 为零；端点在 CIE 表外，响应为零。运行时只需一次一维线性采样，表外落在零值端点。

1024 项占 8 KiB。有符号通道相消会放大独立量化的亮度误差；烘焙时先量化 G、B，再由目标 $Y$ 和已量化的 G、B 求 R。在 359–831 nm 上等距取 50,001 点，对量化后的 LUT 做理想线性插值，转回 XYZ 并与逐段插值的 CIE 参考比较。在亮度增益达到峰值 1% 的区间内，$Y$ 最大相对误差约为 0.308%，CIE 1976 $u'v'$ 最大距离约为 0.000218；两项均不含 GPU 纹理插值误差。

### 黑体 LUT

[`Tools/BlackbodyLut/generate.py`](../NPGS/Tools/BlackbodyLut/generate.py) 使用来自 [GR-raytracing](https://gitea.phy-yingjie.wang/wyj/GR-raytracing) 的[真空波长版 CIE 1931 2° 表](../NPGS/Tools/BlackbodyLut/CIE_xyz_1931_2deg_vacuum.csv)积分普朗克谱。本仓库的 CSV 原样取自上游提交 [`d39e233ec0340e423d3c682d1dfdb4b05600fb0b`](https://gitea.phy-yingjie.wang/wyj/GR-raytracing/commit/d39e233ec0340e423d3c682d1dfdb4b05600fb0b) 的 `assets/CIE_xyz_1931_2deg_vacuum.csv`（SHA-256 `d82184a7154db23c8272ffadf6ab897bf87aeacd978efd2f0cb2e76529d70fa2`）。该表用 Ciddor 标准干空气折射率将原表的波长节点换算为真空波长，XYZ 色匹配函数值保持不变。生成器在每个非等宽真空波长区间内线性插值色匹配函数，用两点 Gauss–Legendre 求积，权重包含区间宽度。构建直接读取仓库内的 CSV。

该 CSV 的署名与再分发条款见[资源与许可证](../doc/licensing.md#cie-1931-真空波长表)。

生成的两份无头部纹理各有 256 项：`BlackbodyColor.rgba16f` 存归一到 $Y=1$ 的有符号线性 sRGB，`BlackbodyLuminance.r32f` 存 $\log_2[(Y(T)/T)/(Y(10^5\,\mathrm K)/10^5\,\mathrm K)]$ 。两表在 $\sqrt{100\,\mathrm K/T}\in[0,1]$ 上等距；热端用瑞利–金斯极限，低于 100 K 的亮度从末端值连续地接上以真空波长上界约 830.228 nm 为基准的维恩尾。

两份文件都是小端裸数据，只上传一层 mip；色度表的 A 通道固定为零。调整尺寸或采样坐标时，同步更新生成器、[应用端纹理定义](../NPGS/Sources/Program/Application.cpp)和[着色器的 `BlackbodyLutCoord`](../NPGS/Sources/Engine/Shaders/BlackHole_common.glsl)。加载器按文件长度校验，不能区分等长的其他编码。

表长和亮度标尺的取舍：

- 选型原型直接对 GR 曲线取样，把 $\ln(Y(T)/(AT))$ 存成 FP32， $A$ 为 $Y/T$ 的瑞利–金斯极限。在 $1/T\in[10^{-9},10^{-2}]\,\mathrm K^{-1}$ 的 28,000 个对数等距点和 $g\in[0.25,4]$ 的 65 个对数等距点上，按下文相同的 100 K 下限比较亮度比。用真空波长参考重跑后，128、256、512 项的最大抽样相对误差分别约为 **0.435%、0.107%、0.027%**。选 256 项时，色度与亮度纹理合计 **3 KiB**。下文则复核本项目生成的成品纹理。
- 100 K 的可见光 $Y$ 已不足 100,000 K 参考亮度的 $10^{-84}$ ，所以表到此为止，更冷处沿用连续的维恩尾近似，不设人为熄灭点。
- 100,000 K 是热盘的固定亮度标尺，接近仓库有盘场景的盘峰温度。统一用 $Y(10^5\,\mathrm K)$ 作分母，可保留跨场景由吸积率等参数引起的亮度差；整体亮度仍可用 `Brightmut` 调整。

复核时，先用 `cmake --build build/release --target npgs_resources` 生成纹理，按着色器坐标对量化后的 texel 做理想线性插值。参考 LUT 和表外求值代码均取自与 CSV 相同的 GR-raytracing 提交。参考资产为 `assets/blackbody/cie1931_2deg_xyz_1024.grbblut`（`GRBBLUT4`，SHA-256 `c209bc6c6fab2d9089ee09d430ca4ad88c7fd36b3acfbf99c74e2ec3d7365db0`）。表内按 `log(T)` 对 XYZ 做四点三次插值；表外使用 GR 的 `src/blackbody_common.c`（SHA-256 `613aff6c8e38ae35ceb64fd182bb9bc11f0d4af16aa4ffd15567e5aba9729d28`）中的冷端 `blackbody_low_hybrid_log_xyz` 与热端三项 `blackbody_rayleigh_jeans_xyz`。冷端输出为 $(\ln X,\ln Y,\ln Z)$ ，转线性 XYZ 时逐通道取 `exp`；求亮度比时可先用两温度的 $\ln Y$ 相减，再取指数，以免先还原低温 $Y$ 时下溢。

- **色度：** 在 400.01–100,000 K 取 10,001 个对数等距点，将色度纹理插值后的有符号 RGB 转回 XYZ，与参考比较 CIE 1976 $u'v'$ 距离。以逐区间 16 点 Gauss–Legendre 积分为参考，最大抽样差约为 `0.000103`。
- **亮度：** 在 100– $10^9$ K 取 20,000 个对数等距点，与参考的 $Y(T)/Y(10^5\,\mathrm K)$ 比较；频移取 $g\in[0.25,4]$ 的 65 个对数等距点，比较 $Y(gT)/Y(T)$ ，只计入原温和移温都不低于 100 K 的样点。两项最大抽样相对误差均约为 **0.108%**。

归一化亮度也用真空波长表逐区间的 16 点 Gauss–Legendre 直接积分复核，最大抽样差在上述取整精度下相同。这些结果不包含 GPU 插值误差，也不验证 NPGS 的 100 K 以下维恩尾。

支持 `R32_SFLOAT` 线性过滤的设备用一次硬件插值查询亮度。否则在启动时为 prepass 和 composite 选择 `BLACKBODY_MANUAL_LUMINANCE_FILTER` 变体，以最近邻采样器绑定同一张表，读取相邻两个 texel 后线性插值，坐标在表端夹取。色度始终用一次硬件插值。

体积盘先将物理频移系数 $g$ 提到 `disk.frequency_shift_exponent` 次幂（范围 `[0, 4]`），再用 `disk.shift_max` 限幅（范围 `[1, 64]`）。色度和相对亮度 $Y(T_{\rm obs})/Y(10^5\,\mathrm K)$ 以同一个移温为基准；`render.photon_ring_color_temp_boost` 只额外提高色度的查表温度。指数默认 `1`，保留限幅内的物理频移；`0` 禁用体积盘频移。`disk.blackbody_intensity_exponent` 保留用于读取既有场景，但不再调制体积盘；两个 `redshift_*_exponent` 参数仍用于图片盘。

喷流、致密星和网格共用等 Y 色度表，各自计算亮度。

### 吸积盘与视界模型

体积盘以 Kerr ISCO 的辐射效率 $1-E_{\rm ISCO}$ 换算爱丁顿吸积率，沿用牛顿薄盘的径向温度剖面。频移和偏振使用同一个圆轨道发射者四速度。

薄盘温度标尺来自 $T^4=\frac{3GM\dot M}{8\pi\sigma r^3}(1-\sqrt{r_{\rm in}/r})$ ，其中 $\sigma$ 是斯特藩–玻尔兹曼常数。取 $\eta=1-E_{\rm ISCO}$ ，则 $\dot M=\dot m L_{\rm Edd}/(\eta c^2)$ ，其中 $\dot m$ 是场景吸积率（爱丁顿吸积率的倍数）。旧实现采用 $L_{\rm Edd}/M\simeq 6.327\,\mu\,\mathrm{W\,kg^{-1}}$ ， $\mu$ 为场景中的比荷倒数因子。

代入 $M=mM_\odot$ 和 $r=xR_s$ ，其中 $m$ 是以太阳质量为单位的 `iBlackHoleMassSol`， $x$ 是以 $R_s=2GM/c^2$ 为单位的着色器半径，可将 $T^4$ 写成 $K\,\mu\dot m/(\eta m x^3)\,(1-\sqrt{x_{\rm in}/x})$ 。合并系数

$$
K=\frac{3GM_\odot}{8\pi\sigma(2GM_\odot/c^2)^3}\frac{(L_{\rm Edd}/M)_{\mu=1}M_\odot}{c^2}
$$

约为 $1.52\times10^{30}\,\mathrm K^4$ ；着色器沿用历史值 `1.52491e30`。

渲染统一使用 `max(disk.inner_radius_rs, ISCO)` 作为内半径。场景参数仍记录用户输入的半径。批量截图会为每个取景任务另设内半径；有视界时，还要求内半径至少为外视界加 `0.1 Rs`。

CPU 仅在自旋或电荷变化时重算视界半间距和 ISCO，在 ISCO 或输入内半径变化时更新限幅结果。视界判别先把 $a_*^2$ 舍入到 FP32，再按 $(1-a_*^2)-Q_*^2$ 的顺序做两次 FP32 减法。负值表示无视界，零表示极端。ISCO 求解、相机与着色器共用据此计算的带符号半间距。带电黑洞使用 Kerr–Newman ISCO；超极端几何沿用温度模型的 Kerr 回退。

Kerr–Newman ISCO 求解在无量纲半径 $x=r/M$ 上搜索，沿用原批量截图求解器的经验阈值。圆轨道能量分母的无量纲判别式 $F\le10^{-15}$ 时拒绝该采样点，避免对非正或近零的值开方后作分母。黄金分割搜索的左端为 $\max(1,q^2)+10^{-5}$ ，其中 $q^2=(Q/M)^2$ 为求解器使用的无量纲电荷平方；偏移使左端避开 $x=1$ 和根号 $\sqrt{x-q^2}$ 的定义域边界。右端为 $x=15$ ，即 $15M$ 。当区间宽度不大于 $10^{-11}$ （以 $r/M$ 计）时停止并取中点；这是迭代停止条件，不是 ISCO 结果的误差上界。

## 测试维护

默认 CTest 运行 CPU 与静态检查：

| 测试 | 关注点 |
| --- | --- |
| `npgs-scroll` | 滚轮百分比设置、分数输入、正反向倍率、禁用调整与相机模式 |
| `npgs-imgui-fonts` | 字体选择、动态字形、字号 / framebuffer scale、纹理协议与容量检查 |
| `npgs-imgui-cjk` | 系统 CJK 字体覆盖；缺少相应字体时报告跳过 |
| `npgs-ui-hide` | 无窗口验证相机面板收起、子树根归属，以及隐藏或解绑时的输入和捕获清理 |
| `npgs-locale-*` | 启动语言的环境变量优先级、翻译回退与手动切换；无需安装对应 locale |
| `npgs-resource-layout` | 资源布局与生成清单的一致性，独立检查 HDR 和截图着色器 |
| `npgs-spirv` | Vulkan 1.4 SPIR-V 校验与主管线产物，需要 `spirv-val` |
| `npgs-acceptance-selftest` | 测试辅助脚本的进程、超时与结果判定 |
| `npgs-cli` | 帮助、参数组合和错误退出码 |

`linux-resources` preset 运行资源与着色器相关检查。默认 CPU 检查适用于无图形会话的构建主机。

测试脚本的持久日志默认保存在仓库的 `local/acceptance/`。临时 fixture 使用 Python `tempfile`，可通过 `TMPDIR` 选择临时目录。

### 图形测试

`NPGS_TEST_WAYLAND=ON` 会启用实际创建窗口、执行渲染与缩放的 `npgs-wayland` 测试，需要可用的 Wayland 会话和 Vulkan 设备。

有限帧运行以成功 present 计数；缩放测试需要实际 framebuffer 变化、swapchain 重建及重建后的 present。测试尺寸由 compositor 最终决定。人工检查应覆盖画面、中文 UI、相机、键鼠、缩放、关闭和截图。

检查 HDR 呈现路径时，在相机面板中切换可用的输出模式。若 scRGB 和 HDR10 都可用，分别验证 `scRGB → HDR10 → scRGB`，以及与 SDR 的往返切换；在各模式下调整窗口大小。对照日志中的 `Presentation color path` 确认实际色彩空间，观察缩放后是否继续呈现。另可用 `--measure` 核对测量运行的交换链格式和色彩空间；这些字段不验证像素输出或显示亮度。

需要复查批量截图时，在 SDR 和可用的 HDR 路径下分别手动按一次 `Ctrl+Alt+S`，确认写出 `3840×2160` 的 `.hdr`，并在完成后恢复窗口呈现。该操作会进行多帧 4K 渲染，不纳入常规自动化测试。

## 静态场景性能测量

在 Wayland 会话中，从仓库根目录运行：

```sh
./build/release/bin/npgs --measure benchmarks/scenes/mid-disk-equatorial.json --output result.json \
  --width 1920 --height 1080 --warmup-frames 60 --frames-per-sample 1 --samples 300
```

目标分辨率默认是 `1280×960`。三个采样参数的默认值依次是 `60`、`1`、`250`。Debug 也支持同一入口；比较性能时使用相同构建类型，通常用 Release。

`--output` 指定本次测量结果的保存路径。结果中的 `scene` 记录补齐默认值后的场景参数。其中 `disk.inner_radius_rs` 仍是输入值，渲染时的 ISCO 限幅不会写回。`resolution_px` 记录实际渲染尺寸，`present_mode` 记录实际呈现模式，`swapchain_format` 与 `swapchain_color_space` 记录实际交换链组合。比较帧时间时需区分 SDR、scRGB 和 HDR10 的呈现路径。`validation` 表示应用是否通过 `--validation` 显式请求 Khronos 验证层。

### 场景参数

- `position_rs` 是相机相对黑洞中心的位置，以 Schwarzschild 半径为单位。`forward` 和 `up` 是世界坐标方向，`fov_deg` 是水平视场角。普通相机使用世界 `+Y` 作为盘法向和自旋正向。
- `camera.tetrad` 可替代 `forward` 和 `up`。填写 `coordinates`（`"ingoing"` 或 `"outgoing"`）、四速度 `u` 和对应相机局部 `+X/+Y/+Z` 的三个空间基向量 `e1/e2/e3`；镜头中心沿局部 `-Z`。向量分量按 Kerr–Schild 坐标的 `[x, y, z, t]` 排列，标架应在 `position_rs` 和 `black_hole.time_rs` 指定的同一坐标分支和时空点上正交归一。
- 自定义文件的 `black_hole`、`disk` 和 `render` 中未填的参数沿用程序默认值。`disk.texture` 设为 `null` 明确选择体积盘，也可填写 `Assets/Textures/Disk/` 下的文件名来使用图片盘。选择图片盘会将 `thickness_rs` 和 `hopper` 设为 `0`，并关闭预通道；显式设置的 `render.prepass` 可以覆盖预通道状态。

### 计时与尺寸

- `frame_time_ms` 按采样顺序记录毫秒值。`--frames-per-sample` 为 1 时记录逐帧间隔，大于 1 时记录每组连续帧的平均间隔。通常两端都是应用侧 `present` 成功返回的时刻；预热为 `0` 时，首组从目标尺寸下首帧的事件处理和共享资源 fence 等待之后开始计时。帧间隔包含 CPU 工作和等待，不代表 GPU 独占耗时或画面实际显示时刻。
- 测量跳过交互界面更新和 ImGui 绘制，仍执行共享渲染流程中的 UI 背景模糊。启动仍需正常的 UI 字体和资源。
- Wayland 最终决定窗口大小。初始化阶段对首个可绘制 framebuffer 的等待上限约为 15 秒；开始创建首条交换链后，可恢复的 WSI 错误另有约 15 秒的重试期限。进入渲染循环后，再单独等待约 15 秒以达到 `--width`、`--height` 指定的实际渲染尺寸。只有目标尺寸下成功呈现的帧计入预热；如果预热已开始后中断，预热计数和目标尺寸等待期限重新开始。正式采样期间尺寸变化或交换链重建会使本次测量失败。

### 仓库自带场景

[`benchmarks/scenes/`](../benchmarks/scenes/) 下的场景显式填写所有可配置的场景参数，避免程序默认值变化影响基线。新增场景参数时，同步在这些文件中指定取值。

| 场景 | 相机坐标距离 | 视图 | 吸积率（爱丁顿吸积率倍数） |
| --- | ---: | --- | ---: |
| `far-no-disk.json` | 100 Rs | 远景，朝向黑洞，无盘 | 0 |
| `mid-no-disk.json` | 32 Rs | 赤道面视角，无盘，作为同视角对照 | 0 |
| `mid-disk-equatorial.json` | 32 Rs | 从盘外沿赤道面看体积盘 | 0.03 |
| `near-disk-inclined.json` | 4 Rs | 从盘面上方斜视内盘，使用显式标架 | 0.03 |
| `near-shadow-edge.json` | 4 Rs | 3° FOV 对准理论阴影边界，覆盖在光子球附近绕转的光线 | 0 |
| `naked-ring.json` | 约 1.36 Rs | 自旋参数 1.2、无视界，镜头朝向裸奇环附近 | 0 |
| `between-horizons.json` | 0.55 Rs | 落体观察者位于外视界与内视界之间 | 0 |
| `inside-inner-horizon.json` | 0.12 Rs | 落体观察者位于内视界以内 | 0 |

两份有盘场景使用相同的 Schwarzschild 黑洞、体积盘参数和吸积率，并关闭喷流。赤道面视角覆盖沿盘面穿行的光线；近景斜视覆盖从盘面上方穿入内盘的光线。斜视场景的观察者四速度相对当地静止观察者径向向内 `0.35c`，测量时相机位置固定。

阴影边缘场景使用 Schwarzschild 临界光线在相机处的入射角设置指向，并关闭阴影剔除。两个内部场景使用同一个 Kerr 黑洞（外、内视界分别在 `0.8 Rs` 与 `0.2 Rs`），开启最大延拓；标架取自沿自旋轴从无穷远静止落入的观察者，镜头斜向落入方向。两份文件各固定一个位置和对应的瞬时四速度。

## 辅助生成工具

| 工具 | 用途 |
| --- | --- |
| [`TieAsTupleGenerator.py`](../NPGS/Tools/CodeGenerator/TieAsTupleGenerator.py) | 生成结构化绑定与 tuple 转换的 C++ 重载 |
| [`H-R_Diagram_Fitting.py`](../NPGS/Tools/H-RDiagram/H-R_Diagram_Fitting.py) | 从配套 H–R 图提取曲线并生成 CSV，需要 NumPy 与 OpenCV |

两个工具默认输出到仓库的 `local/generated/`，可用 `--output` 指定输出位置。

## 文档维护

用户文档放在 `doc/`，架构和维护方法放在 `doc-dev/`。本机开发记录、诊断证据与运行日志放在 Git 忽略的 `local/`。
