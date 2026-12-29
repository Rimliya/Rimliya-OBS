# Rimliya Studio for OBS

在 OBS Studio 的同一个停靠面板里管理 B 站开播、弹幕、录制、Spout2 和 NDI®。弹幕也可以放在桌面或副屏上，独立调整大小和透明度。

这是适用于 **Windows x64 和 OBS Studio 33.0.3** 的第三方插件。插件在 OBS 菜单中显示为 **Rimliya Studio**。

## [0.1.3 预览版](https://github.com/Rimliya/Rimliya-OBS/releases/tag/v0.1.3)

工作台标题会随实际字宽调整。停靠栏变窄时，先隐藏时钟，再按需隐藏 STUDIO，优先保留 RIMLIYA。直播、录制和输出卡片的标题、按钮和状态文字改用灰度抗锯齿，减少红蓝彩边。拖宽停靠栏后，省略的状态文字会立即恢复。

## 选择安装包

[查看字体效果对照](https://github.com/Rimliya/Rimliya-OBS/releases/tag/v0.1.3) · [SHA-256 校验表](https://github.com/Rimliya/Rimliya-OBS/releases/download/v0.1.3/SHA256SUMS.txt)

| 使用场景 | 下载 | 操作 |
| --- | --- | --- |
| 首次体验 | [便携体验包](https://github.com/Rimliya/Rimliya-OBS/releases/download/v0.1.3/Rimliya-Studio-0.1.3-OBS33-Win64.zip) | 完整解压，退出 OBS，运行「打开隔离体验版.cmd」 |
| 系统插件目录已安装 0.1.2 | [一键更新包](https://github.com/Rimliya/Rimliya-OBS/releases/download/v0.1.3/Rimliya-Studio-0.1.3-Update.exe) | 下播并退出 OBS 后运行。再次运行可选择回退至 0.1.2 |
| 自行编译 | [含上游源码的压缩包](https://github.com/Rimliya/Rimliya-OBS/releases/download/v0.1.3/Rimliya-Studio-0.1.3-source.zip) | 按[构建说明](docs/BUILD.md)准备依赖 |

插件 DLL 和更新程序均未签名。请勿在同一 OBS 实例中同时加载独立的 Kaibo、Spout2、DistroAV 或旧版 OBS-NDI。

## 日常版从 0.1.2 更新

双击 `Rimliya-Studio-0.1.3-Update.exe`，按 Windows 提示确认管理员权限。更新程序会先校验全部 36 个文件，再替换插件 DLL。它不会下载其他软件，也不会更改账号、场景或推流配置。完成后重新打开 OBS。仍在使用 0.1.1 的用户请先用 [0.1.2 更新包](https://github.com/Rimliya/Rimliya-OBS/releases/tag/v0.1.2) 升级。

## 弹幕和直播分区

- **弹幕性能**  工作台和桌面窗复用可见文字，桌面窗也会复用描边。收到新消息就请求绘制。回看时，工作台会尽量停在正在阅读的消息上，桌面窗仍跟随最新弹幕。[查看新旧版对照测试](docs/performance/v0.1.2.md)
- **工作台弹幕**可以上下拖动消息框底部的短横条。双击底边恢复默认高度。宽度跟随停靠栏。聚焦消息框后也可以按 ↑、↓ 和 Home 调整或复原。
- **桌面弹幕**关闭「鼠标点透」后，拖动标题栏移动窗口，拖动四边或四角调整大小。背景不透明度为 0% 时仍可抓住边缘。「找回窗口」会解锁并移回当前屏幕，尽量保留原尺寸。两处大小分别保存。
- **直播分区**在浅色和深色工作台中使用独立的行颜色。勾号标出已选分区。列表优先在屏幕可用范围内展开，空间紧张或输入搜索时隐藏最近使用的快捷项。

## 从隔离体验版开始

1. 先退出日常 OBS。双击「打开隔离体验版.cmd」。如果没有 preview，首次启动会从本机 OBS 33.0.3 复制一个新的便携目录。若没有找到 OBS，可在 PowerShell 中运行下方命令并指定安装目录。
2. 在 OBS 的「工具」或「停靠窗口」里选择 Rimliya Studio。建议侧栏宽度为 350 至 400 个逻辑像素。右上角可切换深浅主题。
3. 想先看桌面弹幕，切到「弹幕」，点「样式预览」并开启「桌面显示」。预览文字均为演示内容，无需登录。
4. 使用真实弹幕时，先结束预览，输入公开直播间号或短号，点「连接」。登录 Kaibo 后「我的房间」可直接填入自己的房间号。接收弹幕不需要推流。没有弹幕时会显示等待状态。
5. 拖动标题栏移动悬浮窗，拉四边或四角缩放。锁形图标开启点透，隐藏标题栏。回到弹幕页关闭「鼠标点透」或点「找回窗口」即可恢复。隐藏悬浮窗不会断开弹幕，停止接收请点「断开」。

~~~powershell
pwsh -NoProfile -File .\prepare-preview.ps1 -Obs 'D:\Software\obs-studio'
~~~

便携版从空白场景和独立配置开始。使用前检查音频设备、画布、录像目录和服务设置。脚本只在本目录内创建副本，不读取日常 OBS 的场景、配置、Cookie 或推流密钥。脚本不覆盖已有 preview。已创建的副本也可以直接运行 preview\bin\64bit\obs64.exe，保留便携标记文件和完整目录结构。将目录移到新电脑时，建议用插件包重新创建副本。

## 四个页面

- **总览**显示当前场景、输出分辨率、OBS 帧率、平均渲染耗时和录像盘可用空间。点击图表查看渲染延迟、编码跳帧和网络丢帧。渲染和编码计数从上次视频重置起累计，网络计数只在推流时显示。停止录制需要在 4 秒内再点一次确认。
- **B 站**保留 Kaibo 的扫码认证、标题、分区、公告、开关播、热键及服务备份逻辑。首次登录要主动点「获取登录二维码」。登录凭据由当前 Windows 用户的 DPAPI 保护。整合版使用独立配置，不导入旧登录。登录后会正常访问 B 站刷新信息，开播前检查 Kaibo 中的开关播联动选项。没有实测真实开播及服务恢复，不建议直接在正式直播中第一次试用。
- **信号**可向场景添加 Spout2 或 NDI 来源。可单独设置 Spout2、NDI 主画面和 NDI 预览的名称，按「保存全部设置」生效。在总览开关输出。改名或更换分组前先关闭该输出。Spout2 接收和滤镜要求 Direct3D 11。NDI 主画面带音频，预览仅视频。NDI 启动和切换配置时默认关闭，Spout2 可选启动即发送。主动开启局域网输出前请确认网络和场景内容。NDI Runtime 6.3.0 及以上另装，未附带运行库。没有它时其他功能仍可用。
- **弹幕**使用匿名公开 WebSocket，只显示新收到的文字弹幕。不会发言，不读取 Kaibo 的登录 Cookie。最多保留最近 100 条，滚轮回看，双击回到底部。清空或退出后不在磁盘保存消息。断线自动重试最多三次，拒绝访问时请稍后手动重连。接口、昵称脱敏和访问限制取决于平台，私密、加密和受限房间不支持。暂不显示礼物、付费留言或图片表情。

桌面窗独立于停靠面板。正常使用时 OBS 进程仍需运行。在窗口化、无边框或副屏使用。独占全屏可能遮挡它。悬浮窗不自动加入 OBS 场景。程序请求 Windows 将悬浮窗排除在录屏之外，某些采集路径仍可能捕获，请先看 OBS 预览并做一次短录。详见 [Microsoft 的窗口捕获说明](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowdisplayaffinity)。

## 便携版手动部署和回退

- 仅向干净的 33.0.3 便携版根目录合并 plugins 目录，保留 plugins\rimliya-obs\rimliya-obs.dll 及 data 子目录。不要把测试目录中的 DLL 拷入日常 OBS。
- 同一实例请不要并装 obs-kaibo、win-spout、distroav 或旧 obs-ndi。发现已知冲突时套件会拒绝加载，在 OBS 日志中记录冲突项。若原场景使用这些来源或滤镜，先备份，保留日常 OBS 作为回退入口。
- 试用结束后关闭便携版，打开原来的 OBS 即可。体验版的账号数据在 preview\config\obs-studio\plugin_config\rimliya-obs。分享文件时只分享插件压缩包和配套源码，勿转发使用过的 preview。
- 插件 DLL 未签名。主程序、libobs 和游戏捕获均来自原有官方安装，插件没有复制证书、改写捕获文件或注册根证书。本版没有进行反作弊网游实测。

[构建和复测](docs/BUILD.md) · [来源与许可](docs/NOTICES.md)

NDI® is a registered trademark of Vizrt NDI AB. [NDI](https://ndi.video/)
