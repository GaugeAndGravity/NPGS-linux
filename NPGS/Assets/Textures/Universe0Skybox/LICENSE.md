# 默认 HDR 天空盒：来源与许可

本目录的六张面图由 [GR-raytracing](https://gitea.phy-yingjie.wang/wyj/GR-raytracing) 离线渲染，使用 2MASS 恒星星表和 Hα 巡天数据分层导出 HDR 立方体面图。

- **恒星：**[2MASS All-Sky Point Source Catalog（PSC）](https://www.ipac.caltech.edu/2mass/releases/allsky/doc/sec1_1.html#a)，参见 [Skrutskie et al. (2006)](https://ui.adsabs.harvard.edu/abs/2006AJ....131.1163S/abstract)。原始星表由 NASA/IPAC IRSA 公开提供，使用条款见 [Data.gov 的 Access & Use](https://catalog.data.gov/dataset/2mass-all-sky-point-source-catalog) 和 [IRSA 数据使用条款](https://irsa.ipac.caltech.edu/data_use_terms.html)。
- **Hα：**离线渲染器的 [NSNS DR0.2 / Finkbeiner v1.1 全天混合图](https://gitea.phy-yingjie.wang/wyj/GR-raytracing/src/commit/e14d7f8804b05e271a630fc5f9fbbce64b444cb1/assets/halpha/halpha-nsns-dr0.2-manifest.json)。ICRS 赤纬 −12° 以北采用 Stefan Ziegenbalg 的 [Northern Sky Narrowband Survey DR0.2 Hα HiPS](https://www.simg.de/nebulae3/dr0_2/halpha/properties)，其背景校正和亮度定标使用 WHAM 数据；−16° 以南采用 Douglas P. Finkbeiner 的 [`Halpha_map.fits` v1.1](https://lambda.gsfc.nasa.gov/product/foreground/fg_halpha_get.html)，两者之间平滑混合。[Finkbeiner (2003)](https://doi.org/10.1086/374411) 汇合了 WHAM、VTSS 和 SHASSA；[NASA SkyView](https://skyview.gsfc.nasa.gov/current/cgi/survey.pl?survey=halpha) 将这一成图标为公有领域。

NSNS 数据及其混合图适用 [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)。本目录的六张 HDR 面图含有该数据的改编内容，按同一许可分发：仅限非商业用途，保留上述来源、署名和许可链接，注明混合、渲染等改动，并按同一许可分享改编版本。面图的非商业再分发条件与上游 2MASS 星表的使用条款分别适用。项目代码的 GPLv3 不替代天空盒的授权。

[2MASS 标准署名](https://irsa.ipac.caltech.edu/data/2MASS/docs/releases/allsky/doc/sec1_8b.html)：

> This publication makes use of data products from the Two Micron All Sky Survey, which is a joint project of the University of Massachusetts and the Infrared Processing and Analysis Center/California Institute of Technology, funded by the National Aeronautics and Space Administration and the National Science Foundation.
