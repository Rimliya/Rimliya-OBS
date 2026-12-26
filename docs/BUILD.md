# 构建与复测

## 构建

在 Windows x64 上使用 Python 3.11 或更新版、PowerShell 7、带 x64 C++ 工具链的 Visual Studio Build Tools，以及官方 OBS 33.0.3 x64。无需全局安装 CMake、Ninja 或 Qt。以下命令在源码目录运行。

~~~powershell
pwsh -NoProfile -File .\build.ps1 -Obs 'D:\Software\obs-studio' -WithTests -Clean
python .\tools\package.py
~~~

- tools/sources.json 锁定 12 个归档及 SHA-256。tools/fetch.py 下载到 .cache，先核对哈希，再解压到 upstream 和 .cache 下的工具目录。源码包保留 6 个项目源码快照。首次在新电脑上构建仍需获取 Qt、OBS 依赖包、Windows SDK、CMake 和 Ninja。所有归档齐全后可用 -Offline。
- tools/prepare.py 从本机 OBS 导出表生成导入库，并把三个插件的入口、配置与主题适配生成到 build/generated。它不修改上游工作副本或 OBS 安装。更改适配逻辑请编辑生成器和 src。变更源码锁后使用新的构建目录。
- build.ps1 用于单独的 PowerShell 子进程，MSVC、SDK 和 Qt 环境更改只在该进程内生效。编译命令用实际的 cl 输出检测本地化包含前缀，便于 Ninja 正确追踪头文件。构建时把上游 SpoutCopy.cpp 的 CP1252 署名注释转换为 UTF-8，避免中文编译环境下的 C4828 警告。
- stage\plugins\rimliya-obs 是交付目录。build\offline 下的同名模块为断网模拟测试构建，build\rim-qa.dll 只用于驱动临时 OBS。不要部署 build 目录。

## 复测

关闭其余 OBS，按顺序运行。自动复测只使用 .cache 内的专用便携环境。不要在这些目录登录或添加个人场景。脚本排除了 win-capture、win-dshow、win-wasapi，以避免实际捕获应用、相机和本机音频。空白对照与插件实验使用相同限制。

~~~powershell
$env:Path = "D:\Software\obs-studio\bin\64bit;$env:Path"
.\build\kaibo-tests\kaibo-tests.exe
.\build\chat-tests.exe
pwsh -NoProfile -File tests\run.ps1 -Control -Case control
pwsh -NoProfile -File tests\run.ps1 -NoNdi -Narrow -Chat -Case narrow
pwsh -NoProfile -File tests\run.ps1 -Wide -OfflineBili -Case editor
pwsh -NoProfile -File tests\run.ps1 -Wide -NdiLoop -Case localndi
pwsh -NoProfile -File tests\run.ps1 -Wide -Roundtrip -Steady -Case stable -Timeout 85
python tests\verify-media.py stable
~~~

- -Control 检查没有整合插件时的启动与退出。
- -NoNdi 通过进程环境跳过 NDI 加载，不需要卸载系统运行库。-OfflineBili 使用单独的测试插件，模拟二维码、已扫码、已确认和直播间编辑，不调用 B 站登录服务。-Chat 测试原生悬浮窗、点透、关闭停靠面板及重新找回。
- -NdiLoop 需要 NDI Runtime，使用进程级 NDI_CONFIG_DIR、127.0.0.1、独立分组和生成的纯色场景。-Roundtrip 在 .cache\portable-33\media 录制纯色测试视频。-Steady 会在启动后再做 20 秒统计。验证录像需要 PATH 中的 ffmpeg 和 ffprobe。
- 可以为 -Chat 附加 -PublicRoom 和公开直播间号，超时建议设为 75 秒。此项明确发起只读网络连接，测试输出只有消息数。截图在连接前完成。独立协议测试也支持 chat-tests.exe --public-room 和房间号。
- 可将 -PluginRoot 指向解压的 plugins\rimliya-obs 子目录，检查交付件。QA 截图及简化日志保存在 evidence 下。复测报告应注明运行环境及是否观察到真实弹幕，不能用心跳替代消息验收。
