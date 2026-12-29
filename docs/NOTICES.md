# 来源与许可

Rimliya Studio 是本地集成预览。新增代码按 GNU GPL 第 2 版提供。2026-12-26 的集成修改包括合并模块入口、统一控制面板、保留原来源 ID、分开偏好设置、合并语言文件、调整回调与 NDI 发送资源生命周期、适配 Kaibo 主题及添加独立弹幕接收和悬浮窗。上游文件保留其作者及许可声明。

2026-12-27 的 0.1.1 在 src/area-picker.cpp 中适配上述 Kaibo 快照的分区选择器，保留上游头文件和数据模型，修改分区绘制、弹窗定位和键盘选区。同时增加弹幕框缩放、独立界面测试和离线更新工具。

| 组件 | 固定来源 | 本次使用 |
| --- | --- | --- |
| OBS Studio | [33.0.3](https://github.com/obsproject/obs-studio/tree/33.0.3) | API 头文件与本机签名运行环境。GPL |
| Kaibo | [zninggo 保存的提交 58c7114](https://github.com/zninggo/obs-kaibo/tree/58c71144ee1c709c99e0b6f6f03643191f11f0c7) | 1.2.1 后的快照。GPL-2.0。含 json11 和 Nayuki QR Code generator，均为 MIT |
| OBS Spout2 | [Off World Live 1.15.0](https://github.com/Off-World-Live/obs-spout2-plugin/tree/1.15.0) | 来源、滤镜、输出、热键。GPL-2.0 |
| Spout SDK | [leadedge 的提交 a26f74a](https://github.com/leadedge/Spout2/tree/a26f74a11d43ef74778d73b6741d6805462702c0) | 静态链接，保留 BSD-2-Clause 许可 |
| DistroAV | [6.2.2](https://github.com/DistroAV/DistroAV/tree/6.2.2) | GPL-2.0-or-later。按需加载本机 NDI Runtime |
| Brotli | [Google Brotli 1.2.0](https://github.com/google/brotli/tree/v1.2.0) | 静态解压器，MIT |
| OBS 运行时 | [obs-deps](https://github.com/obsproject/obs-deps/releases/tag/2026-10-23) | Qt、libcurl、zlib、w32-pthreads 等使用运行环境中的动态库 |

完整的源码归档 URL、哈希和构建工具版本在源码包的 tools/sources.json 中。OBS 主程序、Qt、NDI Runtime 不随插件 ZIP 分发。NDI SDK 头文件来自 DistroAV 的构建源，受上游 SDK 协议约束。NDI® is a registered trademark of Vizrt NDI AB. [NDI](https://ndi.video/)

- 弹幕模块使用本项目的 Qt/C++ 实现。Web 请求与连接格式参考 [blivedm 的公开客户端实现](https://github.com/xfgryujk/blivedm/blob/master/blivedm/clients/web.py)，不包含 Python 客户端或登录凭据。没有接入需要开发者密钥的开放平台应用。
- 本机 NDI 回环复测用独立的 [SDK 配置](https://docs.ndi.video/all/developing-with-ndi/sdk/configuration-files)，限制至回环地址及临时测试分组。没有修改全局 NDI 设置。
- 界面参考 [RELAY Monitor](https://github.com/hansong1994/RELAY-Monitor)、[作者的演示](https://www.bilibili.com/video/BV1daUFzcEPW/)、DawnUI 与 Apple 的交互设计。标题图形、地形线与控制图标由本项目使用 Qt 绘制。Kaibo 自有标识及图标保留上游许可。本地工程不含参考视频、声音或 RELAY 资源。

0.1.3 的标题排版和灰度抗锯齿使用 Qt 绘制，未打包字体文件。各组件许可详见随包的 licenses 目录。
