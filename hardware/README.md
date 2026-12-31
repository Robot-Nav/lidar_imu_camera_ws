# 传感器支架与视场角

- [手持支架版本 1（STL）](./手持支架版本1.STL)
- [P6 手持支架（STEP）](./P6手持支架/)
- MID-360 到 Gemini 335L RGB 光学坐标系的外参（[FAST-LIVO2 YAML](./calibration/mid360-gemini335l/current/mid360_to_gemini335l_rgb.yaml) · [JSON](./calibration/mid360-gemini335l/current/extrinsics.json)）
- 下载 [Livox MID360 扫描视场角可视化](./mid360_3d_interactive.html)，在浏览器中打开 HTML 文件。

## 手持支架

| 手持支架版本 1 | 手持支架版本 2 | 手持支架版本 3 |
| :---: | :---: | :---: |
| ![第一版手持支架，雷达和相机共用一个握柄](./images/handheld-v1.png) | ![第二版手持支架，配侧置电池托架和圆形底座](./images/handheld-v2.png) | ![第三版手持支架，搭载 Livox MID-360、Orbbec Gemini 335L 和 Pico 2 硬同步板](./images/handheld-v3.png) |
| 基础款 | 侧置电池托架 | Gemini 335L · Pico 2 硬同步 |

版本 3 将 Livox MID-360、Orbbec Gemini 335L 和 [Pico 2 硬同步板](./同步板/README_CN.md) 固定在同一支架上。

### MID-360 + Gemini 335L 硬同步｜FAST-LIVO2 实测效果

[**在 B 站观看完整视频（1 分 08 秒）**](https://www.bilibili.com/video/BV1GA2xzFEWX/) · [查看高清截图](./images/mid360-gemini335l-fast-livo2.jpg)

[![MID-360 与 Gemini 335L 硬同步走廊建图，左侧为 FAST-LIVO2 算法输出，右侧为稠密重建](./images/mid360-gemini335l-fast-livo2.jpg)](https://www.bilibili.com/video/BV1GA2xzFEWX/)

两幅图取自同一次走廊采集。左侧是 FAST-LIVO2 直接输出的彩色点云，右侧是后处理得到的稠密点云。

## 3D 打印件

<img width="400" alt="629522958-44064b1e-27bb-43ea-94eb-430dd4f8e14e_compressed" src="https://github.com/user-attachments/assets/11599551-8a58-4386-82f5-277cf04f73ce" />

[Mid360雷达+D435i相机3D打印支架](https://makerworld.com/zh/models/1838891-d435i-and-mid360-radar-vision-integrated-bracket-m)
