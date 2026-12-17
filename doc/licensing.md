# 资源与许可证

[返回首页](../README.md) · [构建与安装](build.md)

项目代码许可证见根目录 [GNU GPL v3](../LICENSE)。第三方代码、纹理、模型、字体和数据适用各自的授权条款。

## 依赖

CMake 下载固定源码依赖时，将可用的上游许可说明安装到 `<prefix>/share/licenses/npgs/`。系统库与系统字体的许可和分发信息由相应软件包提供。

## 资产

发布资源包前，维护者应记录每项资产的来源、许可、署名要求与再分发条件：

| 资源类别 | 打包要求 |
| --- | --- |
| 天空盒、图片盘、按钮及其他纹理 | 补齐来源与授权清单，保留要求的署名 |
| MIST 恒星参数等科研数据 | 核对数据发布条款与引用要求 |
| 第三方模型 | 按原作者授权选用 |

### 默认 HDR 天空盒

参见与六张面图同目录的[来源与许可说明](../NPGS/Assets/Textures/Universe0Skybox/LICENSE.md)。

### CIE 1931 真空波长表

原始数据：国际照明委员会（CIE），2019，[*Colour-matching functions of CIE 1931 standard colorimetric observer*](https://doi.org/10.25039/CIE.DS.xvudnb9b)。[CIE 官方元数据](https://files.cie.co.at/Publications-datasets/CIE_xyz_1931_2deg.csv_metadata.json)注明原始数据采用 [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)。

本仓库原样收录来自 [GR-raytracing](https://gitea.phy-yingjie.wang/wyj/GR-raytracing) 的[真空波长版 CSV](../NPGS/Tools/BlackbodyLut/CIE_xyz_1931_2deg_vacuum.csv)，取自上游提交 [`d39e233ec0340e423d3c682d1dfdb4b05600fb0b`](https://gitea.phy-yingjie.wang/wyj/GR-raytracing/commit/d39e233ec0340e423d3c682d1dfdb4b05600fb0b)。GR-raytracing 将波长列从标准空气波长换算为真空波长，保留 XYZ 色匹配函数值。按该提交的[授权说明](https://gitea.phy-yingjie.wang/wyj/GR-raytracing/src/commit/d39e233ec0340e423d3c682d1dfdb4b05600fb0b/assets/blackbody/README.md#data-attribution-and-licensing)，原始 CIE 数据仍适用 CC BY-SA 4.0；GR-raytracing 在改编中可单独授权的贡献仅按 [GPL 第 3 版](../LICENSE)授权。若该表构成改编作品，可依据 Creative Commons 的[单向兼容规则](https://creativecommons.org/share-your-work/licensing-considerations/compatible-licenses/#by-sa)按 GPLv3 分发改编版，同时保留 CIE 署名、原始来源、许可链接及波长换算说明。
